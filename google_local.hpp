#pragma once
#include "google_discovery.hpp"
#include <netlistmgr.h>
#include <netioapi.h>
#include <set>
#include <winrt/base.h>
#pragma comment(lib,"uuid.lib")

namespace google_tv {
// Расширенный поиск запускается только кнопкой. Используем таблицу соседей
// Windows для локальных интерфейсов частных сетей. Не перебираем подсеть,
// не меняем правила брандмауэра и исключаем туннели и публичные подключения.
inline std::set<ULONG> privateInterfaces(){
    std::set<ULONG> indices;
    winrt::com_ptr<INetworkListManager> manager;
    if(FAILED(CoCreateInstance(CLSID_NetworkListManager,nullptr,CLSCTX_ALL,IID_PPV_ARGS(manager.put()))))return indices;
    winrt::com_ptr<IEnumNetworkConnections> connections;
    if(FAILED(manager->GetNetworkConnections(connections.put())))return indices;
    for(;;){
        winrt::com_ptr<INetworkConnection> item;
        ULONG count=0;
        if(connections->Next(1,item.put(),&count)!=S_OK || !count)break;
        winrt::com_ptr<INetwork> network;
        NLM_NETWORK_CATEGORY category{};
        GUID guid{};MIB_IF_ROW2 row{};
        if(FAILED(item->GetNetwork(network.put())) || FAILED(network->GetCategory(&category)) ||
            category!=NLM_NETWORK_CATEGORY_PRIVATE || FAILED(item->GetAdapterId(&guid)) ||
            ConvertInterfaceGuidToLuid(&guid,&row.InterfaceLuid) || GetIfEntry2(&row))continue;
        if(row.OperStatus==IfOperStatusUp && (row.Type==IF_TYPE_ETHERNET_CSMACD || row.Type==IF_TYPE_IEEE80211))
            indices.insert(row.InterfaceIndex);
    }
    return indices;
}
struct LocalPeer {Text ip;ULONG index;};
inline std::vector<LocalPeer> neighbors(){
    auto allowed=privateInterfaces();
    std::vector<LocalPeer> peers;
    PMIB_IPNET_TABLE2 table=nullptr;
    if(allowed.empty() || GetIpNetTable2(AF_INET,&table))return peers;
    std::unique_ptr<MIB_IPNET_TABLE2,decltype(&FreeMibTable)> release(table,FreeMibTable);
    for(ULONG i=0;i<table->NumEntries && peers.size()<64;i++){
        auto& row=table->Table[i];
        if(!allowed.contains(row.InterfaceIndex) || row.IsRouter || !row.PhysicalAddressLength ||
           row.State==NlnsUnreachable || row.State==NlnsIncomplete || row.State==NlnsPermanent)continue;
        wchar_t ip[INET_ADDRSTRLEN]{};
        if(InetNtopW(AF_INET,&row.Address.Ipv4.sin_addr,ip,INET_ADDRSTRLEN) && webos::localAddress(ip))
            peers.push_back({ip,row.InterfaceIndex});
    }
    return peers;
}
// Порты управления и сопряжения проверяем последовательно, без отправки
// PIN, команд или сертификата. Открытый порт не означает авторизацию.
inline std::vector<LocalPeer> respond(const std::vector<LocalPeer>& peers,unsigned short port){
    std::vector<LocalPeer> ready,waiting;
    std::vector<WSAPOLLFD> sockets;
    struct Close {
        std::vector<WSAPOLLFD>& all;
        ~Close(){for(auto& p:all)closesocket(p.fd);}
    } close{sockets};
    for(auto& peer:peers){
        sockaddr_in target{};target.sin_family=AF_INET;target.sin_port=htons(port);
        if(InetPtonW(AF_INET,peer.ip.c_str(),&target.sin_addr)!=1)continue;
        SOCKET s=socket(AF_INET,SOCK_STREAM,IPPROTO_TCP);
        if(s==INVALID_SOCKET)continue;
        ULONG mode=1,index=htonl(peer.index);
        if(ioctlsocket(s,FIONBIO,&mode) || setsockopt(s,IPPROTO_IP,IP_UNICAST_IF,
            reinterpret_cast<char*>(&index),sizeof(index))){closesocket(s);continue;}
        if(!connect(s,reinterpret_cast<sockaddr*>(&target),sizeof(target))){
            ready.push_back(peer);closesocket(s);continue;
        }
        if(WSAGetLastError()!=WSAEWOULDBLOCK){closesocket(s);continue;}
        sockets.push_back({s,POLLWRNORM,0});waiting.push_back(peer);
    }
    auto end=GetTickCount64()+650;
    while(!sockets.empty() && GetTickCount64()<end){
        if(WSAPoll(sockets.data(),ULONG(sockets.size()),100)<0)break;
        for(size_t i=sockets.size();i-->0;){
            auto& p=sockets[i];
            if(!p.revents)continue;
            int error=0,len=sizeof(error);
            if((p.revents&POLLWRNORM) && !(p.revents&(POLLERR|POLLHUP|POLLNVAL)) &&
                !getsockopt(p.fd,SOL_SOCKET,SO_ERROR,reinterpret_cast<char*>(&error),&len) && !error)
                ready.push_back(waiting[i]);
            closesocket(p.fd);sockets.erase(sockets.begin()+i);waiting.erase(waiting.begin()+i);
        }
    }
    return ready;
}
inline void supplement(std::vector<Endpoint>& devices){
    auto peers=neighbors();
    std::erase_if(peers,[&](auto& p){return std::any_of(devices.begin(),devices.end(),[&](auto& d){return d.ip==p.ip;});});
    for(auto& peer:respond(respond(peers,6466),6467))
        devices.push_back({L"Google TV",peer.ip});
}
}
