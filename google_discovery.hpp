#pragma once
#include "discovery.hpp"
#include "google_protocol.hpp"
#include <thread>
#include <mutex>
#include <atomic>

namespace google_tv {
struct Endpoint {Text name,ip;};
constexpr char service[]="_androidtvremote2._tcp.local";

// Раскрываем ссылки DNS со счётчиком переходов, включая смещения внутри
// пакета. Внешние имена не резолвим и не доверяем адресам из дополнительных
// A-записей. Соединение возможно только с самим локальным отправителем.
inline unsigned word(const Bytes& data,size_t& pos){
    require(pos+2<=data.size());
    unsigned n=(unsigned char)data[pos]*256+(unsigned char)data[pos+1];pos+=2;return n;
}
inline Bytes dnsName(const Bytes& data,size_t& pos){
    size_t cursor=pos;
    bool jumped=false;
    Bytes result;
    for(int count=0;count<64;count++){
        require(cursor<data.size());
        unsigned n=(unsigned char)data[cursor++];
        if((n&192)==192){
            require(cursor<data.size());
            size_t target=(n&63)*256+(unsigned char)data[cursor++];
            if(!jumped)pos=cursor;
            jumped=true;require(target<cursor-2);cursor=target;continue;
        }
        if(!n){if(!jumped)pos=cursor;return result;}
        require(n<64 && cursor+n<=data.size() && result.size()+n<255);
        if(!result.empty())result+='.';
        result.append(data,cursor,n);cursor+=n;
    }
    throw std::runtime_error("DNS name");
}
inline Text advertisedName(const Bytes& data){
    size_t pos=2;
    require((word(data,pos)&0x800f)==0x8000);
    unsigned questions=word(data,pos),records=word(data,pos);
    records+=word(data,pos);records+=word(data,pos);
    require(questions<=16 && records<=200);
    for(unsigned i=0;i<questions;i++){dnsName(data,pos);pos+=4;}
    for(unsigned i=0;i<records;i++){
        auto name=dnsName(data,pos);
        auto type=word(data,pos),klass=word(data,pos)&32767;
        auto ttl=word(data,pos);ttl|=word(data,pos);
        auto len=word(data,pos);require(pos+len<=data.size());
        if(type==12 && klass==1 && ttl && !_stricmp(name.c_str(),service)){
            size_t end=pos;
            Bytes instance=dnsName(data,end);
            auto suffix=Bytes(".")+service;
            require(end==pos+len && instance.size()>suffix.size() &&
                !_stricmp(instance.c_str()+instance.size()-suffix.size(),suffix.c_str()));
            instance.resize(instance.size()-suffix.size());
            require(instance.size()<=80);
            for(unsigned char c:instance)require(c>=32 && c!=127);
            return Text(winrt::to_hstring(instance));
        }
        pos+=len;
    }
    return {};
}
inline std::vector<Endpoint> discover(bool includeCast=false){
    webos::Datagram sock;
    sockaddr_in dest{};dest.sin_family=AF_INET;dest.sin_port=htons(5353);
    InetPtonA(AF_INET,"224.0.0.251",&dest.sin_addr);
    Bytes query(12,0);query[5]=1;
    for(Bytes label:{"_androidtvremote2","_tcp","local"})query+=char(label.size())+label;
    query.append("\0\0\x0c\x80\x01",5);
    // Временный исходящий порт и бит QU запрашивают одноадресный ответ.
    // Это не требует изменения правил брандмауэра или захвата порта Bonjour.
    // При явном поиске также запрашиваем объявление Cast. Оно помогает
    // Windows узнать локального соседа, но само по себе не подтверждает
    // поддержку пульта: для таких ответов проверяются обе службы Remote.
    Bytes cast(12,0);cast[5]=1;
    for(Bytes label:{"_googlecast","_tcp","local"})cast+=char(label.size())+label;
    cast.append("\0\0\x0c\x80\x01",5);
    const auto interfaces=webos::interfaces();
    auto request=[&]{
    for(auto address:interfaces){
        if(setsockopt(sock.value,IPPROTO_IP,IP_MULTICAST_IF,reinterpret_cast<char*>(&address),sizeof(address)))continue;
        if(includeCast)sendto(sock.value,cast.data(),int(cast.size()),0,reinterpret_cast<sockaddr*>(&dest),sizeof(dest));
        sendto(sock.value,query.data(),int(query.size()),0,reinterpret_cast<sockaddr*>(&dest),sizeof(dest));
    }
    };
    request();
    bool repeated=false;
    std::vector<Endpoint> result;
    auto end=GetTickCount64()+1900;
    while(GetTickCount64()<end && result.size()<32){
        if(!repeated && GetTickCount64()+1000>=end){
            repeated=true;
            // Повторный стандартный PTR помогает устройствам без поддержки QU.
            query[query.size()-2]=0;request();
        }
        WSAPOLLFD poller{sock.value,POLLRDNORM,0};
        auto ready=WSAPoll(&poller,1,100);
        if(ready<0)break;
        if(!ready)continue;
        char data[8192];sockaddr_in source{};int size=sizeof(source);
        int n=recvfrom(sock.value,data,sizeof(data),0,reinterpret_cast<sockaddr*>(&source),&size);
        wchar_t ip[INET_ADDRSTRLEN]{};
        if(n<12 || source.sin_port!=htons(5353) || !InetNtopW(AF_INET,&source.sin_addr,ip,INET_ADDRSTRLEN) || !webos::localAddress(ip))continue;
        try{
            auto name=advertisedName(Bytes(data,n));
            if(!name.empty() && std::none_of(result.begin(),result.end(),[&](auto& item){return item.ip==ip;}))
                result.push_back({name,ip});
        }catch(...){} // Повреждённая запись не влияет на ответы остальных ТВ.
    }
    return result;
}
}
