#pragma once
#include <string>
#include <optional>
#include <stdexcept>
#include <cstdint>
#include <algorithm>

namespace google_tv {
using Bytes=std::string;
using Text=std::wstring;
inline void require(bool valid){if(!valid)throw std::runtime_error("Google TV protocol");}

// Remote v2 передаёт protobuf с длиной varint. Реализованы только нужные
// скалярные поля и вложенные сообщения. Неизвестные поля пропускаются.
inline Bytes number(uint64_t value){
    Bytes out;
    while(value>=128){out+=char((value&127)|128);value>>=7;}
    return out+char(value);
}
inline Bytes integer(unsigned field,uint64_t value){return number(field*8)+number(value);}
inline Bytes block(unsigned field,const Bytes& data){return number(field*8+2)+number(data.size())+data;}
inline uint64_t decode(const Bytes& data,size_t& pos){
    uint64_t value=0;
    for(unsigned shift=0;shift<64;shift+=7){
        require(pos<data.size());
        unsigned char byte=data[pos++];
        require(shift!=63 || byte<=1);
        value|=uint64_t(byte&127)<<shift;
        if(byte<128)return value;
    }
    throw std::runtime_error("varint");
}
struct Message {
    Bytes data;
    std::optional<Bytes> get(unsigned field,unsigned wire=2)const{
        size_t pos=0;
        while(pos<data.size()){
            auto tag=decode(data,pos);
            require(tag>=8 && tag<=UINT32_MAX);
            auto type=tag&7;
            bool match=(tag>>3)==field && type==wire;
            if(type==0){
                auto start=pos;
                decode(data,pos);
                if(match)return data.substr(start,pos-start);
            }else{
                require(type==1||type==2||type==5);
                auto len=type==2?decode(data,pos):type==1?8ULL:4ULL;
                require(len<=data.size()-pos);
                if(match)return data.substr(pos,size_t(len));
                pos+=size_t(len);
            }
        }
        return {};
    }
    unsigned value(unsigned field)const{
        auto bytes=get(field,0);
        if(!bytes)return 0;
        size_t pos=0;
        return unsigned(decode(*bytes,pos));
    }
};
// Кнопки отправляются как короткие нажатия. Состояние питания и громкость
// обновляет только входящий пакет от телевизора.
inline Bytes button(unsigned key){return block(10,integer(1,key)+integer(2,3));}
inline Bytes pairing(unsigned field,const Bytes& data){
    return integer(1,2)+integer(2,200)+block(field,data);
}
struct State {
    unsigned features=0;
    bool configured=false,active=false;
    std::optional<bool> power,mute;
    int level=0,maximum=0;
    Text model;
    bool volume()const{return active && (features&64) && maximum>0;}
    int percent()const{return maximum?(level*100+maximum/2)/maximum:0;}
    Bytes accept(const Message& packet){
        Bytes response;
        if(packet.get(3))throw std::runtime_error("remote error");
        if(auto data=packet.get(1)){
            Message config{*data};
            features=config.value(1)&(1|2|32|64);
            require((features&2)!=0);
            configured=true;
            if(auto info=config.get(2)){
                auto name=Message{*info}.get(1).value_or("");
                if(name.size()<=80 && name.find_first_not_of("abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789 ._()-")==Bytes::npos)
                    model.assign(name.begin(),name.end());
            }
            response+=block(1,integer(1,features)+block(2,integer(3,1)+block(4,"1")+block(5,"Jarvis Display Control")+block(6,"1")));
        }
        if(packet.get(2)){require(configured);response+=block(2,integer(1,features));}
        if(auto ping=packet.get(8))response+=block(9,integer(1,Message{*ping}.value(1)));
        if(auto vol=packet.get(50)){
            Message values{*vol};
            auto maxLevel=values.value(6),current=values.value(7);
            require(current<=maxLevel && maxLevel<=65535);
            maximum=int(maxLevel);level=int(current);mute=values.value(8)!=0;
        }
        if(auto start=packet.get(40)){
            require(configured);
            active=true;
            if(features&32)power=Message{*start}.value(1)!=0;
        }
        return response;
    }
};
}
