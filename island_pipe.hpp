#pragma once
#include "device_manager.hpp"
#include <sddl.h>
#include <thread>
#include <atomic>
#include <mutex>
#pragma comment(lib,"advapi32.lib")

namespace display {
// JDC/1. Транспорт не читает изменяемые коллекции драйверов. Только
// поток окна вызывает dispatch и ставит проверенные команды в DeviceManager.
class IslandPipe {
    using F=monitor::Feature;
    std::mutex guard;
    Text pending,reply;
    std::map<Text,Text> handles;
    std::jthread thread;
    static bool valid(const Text& value) {
        return !value.empty() && value.size()<=64 &&
            value.find_first_not_of(L"0123456789abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ_.-")==Text::npos;
    }
    static Text field(std::optional<int> value) {
        return value?std::to_wstring(*value):L"-";
    }
    // Наружу передаётся локальная метка вместо адреса ТВ, UUID и пути монитора.
    Text alias(const Text& id) {
        auto& tag=handles[id];
        if(tag.empty())tag=L"display-"+std::to_wstring(handles.size());
        return tag;
    }
    struct Resource {
        HANDLE h{};
        ~Resource(){if(h&&h!=INVALID_HANDLE_VALUE)CloseHandle(h);}
    };
    void serve(std::stop_token stop, HWND owner) {
        Resource token;
        if(!OpenProcessToken(GetCurrentProcess(),TOKEN_QUERY,&token.h))return;
        alignas(TOKEN_USER) BYTE user[512]{};DWORD size=0;
        if(!GetTokenInformation(token.h,TokenUser,user,sizeof(user),&size))return;
        auto sid=reinterpret_cast<TOKEN_USER*>(user)->User.Sid;
        PWSTR raw=nullptr;if(!ConvertSidToStringSidW(sid,&raw))return;
        Text acl=L"D:P(A;;GRGW;;;"+Text(raw)+L")";LocalFree(raw);
        PSECURITY_DESCRIPTOR sd=nullptr;
        if(!ConvertStringSecurityDescriptorToSecurityDescriptorW(acl.c_str(),SDDL_REVISION_1,&sd,nullptr))return;
        SECURITY_ATTRIBUTES sa{sizeof(sa),sd,FALSE};
        Resource pipe{CreateNamedPipeW(LR"(\\.\pipe\Jarvis.DisplayControl.v1)",
            PIPE_ACCESS_DUPLEX|FILE_FLAG_FIRST_PIPE_INSTANCE|FILE_FLAG_OVERLAPPED,
            PIPE_TYPE_MESSAGE|PIPE_READMODE_MESSAGE|PIPE_WAIT|PIPE_REJECT_REMOTE_CLIENTS,1,16384,1024,0,&sa)};
        LocalFree(sd);
        if(pipe.h==INVALID_HANDLE_VALUE)return;
        Resource event{CreateEventW(nullptr,TRUE,FALSE,nullptr)};if(!event.h)return;
        // Отмена незавершённых запросов ограничивает время выхода даже при
        // клиенте, открывшем канал без отправки команды.
        auto io=[&](int operation,void* buffer,DWORD length)->DWORD{
            OVERLAPPED op{};op.hEvent=event.h;ResetEvent(event.h);DWORD bytes{};
            BOOL ok=operation==0?ConnectNamedPipe(pipe.h,&op):operation==1?
                ReadFile(pipe.h,buffer,length,&bytes,&op):WriteFile(pipe.h,buffer,length,&bytes,&op);
            if(!ok){
                auto error=GetLastError();
                if(operation==0&&error==ERROR_PIPE_CONNECTED)return 1;
                if(error!=ERROR_IO_PENDING)return 0;
                for(int n=0;;n++){
                    if(WaitForSingleObject(event.h,40)==WAIT_OBJECT_0)break;
                    if(stop.stop_requested()||(operation&&n>=10)){CancelIoEx(pipe.h,&op);break;}
                }
                if(!GetOverlappedResult(pipe.h,&op,&bytes,TRUE))return 0;
            }
            return operation?bytes:1;
        };
        while(!stop.stop_requested()){
            if(!io(0,nullptr,0)){DisconnectNamedPipe(pipe.h);continue;}
            DWORD client{},own{};
            if(GetNamedPipeClientSessionId(pipe.h,&client)&&ProcessIdToSessionId(GetCurrentProcessId(),&own)&&client==own){
                wchar_t message[512]{};
                auto n=io(1,message,sizeof(message));
                if(n>=2&&n%2==0&&message[n/2-1]==L'\n'){
                    {std::lock_guard lock(guard);pending.assign(message,n/2-1);reply.clear();}
                    PostMessageW(owner,request,0,0);
                    Text result;
                    for(int i=0;i<60&&!stop.stop_requested();i++){
                        Sleep(5);std::lock_guard lock(guard);if(!reply.empty()){result.swap(reply);break;}
                    }
                    {std::lock_guard lock(guard);pending.clear();}
                    if(!result.empty()&&io(2,result.data(),DWORD(result.size()*2)))
                        io(1,message,2); // Клиент закрывает соединение после получения ответа.
                }
            }
            DisconnectNamedPipe(pipe.h);
        }
    }
public:
    static constexpr UINT request=WM_APP+109;
    void start(HWND window){thread=std::jthread([this,window](std::stop_token stop){serve(stop,window);});}
    void stop(){thread.request_stop();if(thread.joinable())thread.join();}
    void dispatch(DeviceManager& manager){
        std::lock_guard lock(guard);
        if(!pending.empty()){reply=process(manager,pending);pending.clear();}
    }
    Text process(DeviceManager& manager,const Text& command){
        const Text error=L"JDC/1\tERROR\n";
        std::wistringstream stream(command);std::vector<Text> fields;Text word;
        while(std::getline(stream,word,L'\t'))fields.push_back(word);
        bool applied=command==L"JDC/1\tLIST";
        if(!applied&&(fields.size()!=5||fields[0]!=L"JDC/1"||fields[1]!=L"SET"||
            command.back()==L'\t'||!valid(fields[2])||!valid(fields[4])))return error;
        Text result=L"JDC/1\tOK\n";
        for(auto& device:manager.list()){
            auto id=alias(device.id);
            auto title=device.title.substr(0,100);
            for(auto& c:title)if(c<32)c=L' ';
            std::optional<int> brightness,volume,mute;
            Text input=L"-";std::vector<Text> choices;
            bool monitor=isMonitor(device.id);
            auto& tv=manager.television;
            if(auto d=manager.screen(device.id)){
                brightness=d->get(F::brightness);volume=d->get(F::volume);
                if(auto m=d->get(F::mute))mute=*m==1?1:0;
                input=field(d->get(F::input));
                for(auto v:d->inputs)choices.push_back(std::to_wstring(v));
            }else if(tv.device.uuid==device.id&&tv.online){
                using webos::Action;
                if(tv.writable&&!tv.denied.contains(Action::brightness))brightness=tv.state.brightness;
                if(!tv.denied.contains(Action::volume))volume=tv.state.volume;
                if(tv.state.muted&&!tv.denied.contains(Action::mute))mute=*tv.state.muted?1:0;
                if(valid(tv.state.activeInput))input=tv.state.activeInput;
                if(!tv.denied.contains(Action::input))for(auto& i:tv.state.inputs)if(valid(i.id))choices.push_back(i.id);
            }
            if(!applied&&device.available&&id==fields[2]){
                auto key=fields[3],value=fields[4];
                if(key==L"input"&&std::find(choices.begin(),choices.end(),value)!=choices.end()){
                    if(monitor)applied=manager.submit(device.id,F::input,_wtoi(value.c_str()));
                    else{manager.tv.post({webos::Task::change,tv.device,webos::Action::input,0,value});applied=true;}
                }else if(value.size()<=3&&value.find_first_not_of(L"0123456789")==Text::npos){
                    int v=_wtoi(value.c_str());
                    if(key==L"brightness"&&brightness&&v<=100)applied=manager.submit(device.id,F::brightness,v);
                    if(key==L"volume"&&volume&&v<=100)applied=manager.submit(device.id,F::volume,v);
                    if(key==L"mute"&&mute&&v<=1)applied=manager.submit(device.id,F::mute,monitor?(v?1:2):v);
                }
            }
            result+=id+L"\t"+title+L"\t"+(device.available?L"1":L"0")+L"\t"+field(brightness)+L"\t"+field(volume)+L"\t"+field(mute)+L"\t"+input;
            for(auto& choice:choices)result+=L"\t"+choice;
            result+=L"\n";
        }
        return applied&&result.size()<=8192?result:error;
    }
};
}
