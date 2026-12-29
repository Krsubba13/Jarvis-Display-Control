#pragma once
#include "google_tls.hpp"
#include "google_local.hpp"
#include "repeat.hpp"
#include <deque>
#include <condition_variable>

namespace google_tv {
constexpr UINT forgetResult=WM_APP+112;
constexpr UINT updated=WM_APP+97;
inline bool isGoogle(const Text& id){return id.starts_with(L"gtv:");}
inline Text identifier(const Bytes& pin){
    auto text=hex(pin);return L"gtv:"+Text(text.begin(),text.end());
}
inline Text pendingId(const Endpoint& item){return L"gtv:new:"+item.ip;}
enum class Phase { idle,connecting,code,online,offline,error };
struct Snapshot {
    std::vector<Endpoint> found;
    unsigned completedScan=0;
    std::map<Text,Endpoint> saved;
    Text id,detail,pairedFrom;
    Endpoint device;
    Phase phase=Phase::idle;
    State remote;
    bool online()const{return phase==Phase::online && remote.active;}
    // Сетевой адрес используется только как подсказка. До принятия
    // команд сеанс повторно сверяет закреплённый открытый ключ.
    Text candidateId(const Endpoint& item)const{
        if(online() && device.ip==item.ip)return id;
        for(auto& [key,known]:saved)if(known.ip==item.ip)return key;
        return pendingId(item);
    }
};
inline std::filesystem::path folder(){
    return webos::storageDirectory().parent_path()/L"DisplayControl"/L"GoogleTV";
}
inline bool validId(const Text& id){
    return isGoogle(id) && id.size()==68 && id.find_first_not_of(L"0123456789abcdef",4)==Text::npos;
}
inline webos::KeyStore store(const Text& id){
    require(validId(id));return webos::KeyStore(folder()/(id.substr(4)+L".dpapi"));
}
inline void eraseProfile(const std::filesystem::path& root,const Text& id){
    require(validId(id));
    std::filesystem::remove(root/(id.substr(4)+L".dpapi"));
}
inline Endpoint endpoint(const Message& profile){
    auto ip=profile.get(1),title=profile.get(2);
    require(ip && title);
    Endpoint item{Text(winrt::to_hstring(*title)),Text(winrt::to_hstring(*ip))};
    require(webos::localAddress(item.ip));return item;
}
inline void persist(const Endpoint& item,const Bytes& pin,const Bytes& key){
    Bytes data=block(1,winrt::to_string(item.ip))+block(2,winrt::to_string(item.name))+block(3,pin)+block(4,key);
    store(identifier(pin)).save(data);
    SecureZeroMemory(data.data(),data.size());
}
inline Bytes proof(const Bytes& client,const Bytes& server,const Text& code){
    require(code.size()==6 && code.find_first_not_of(L"0123456789ABCDEFabcdef")==Text::npos);
    auto value=std::stoul(code,nullptr,16);
    auto hash=digest(client+server+char(value>>8)+char(value));
    require((unsigned char)hash[0]==value>>16);
    return hash;
}

// Поток обнаружения не задерживает ответы на Ping в уже открытом сеансе.
// Снимки передаются окну копированием. Поток TLS единолично владеет ключом.
class Gateway {
    HWND owner{};
    std::mutex guard;
    std::condition_variable signal;
    std::jthread scanner,worker;
    Snapshot published,state;
    bool scanRequested=true,changed=false;
    std::vector<Endpoint> results;
    unsigned sequence=0,requested=0,completed=0;
    // Отдельный номер запроса не позволяет фоновому mDNS завершить
    // пользовательский поиск до проверки локальных соседей.
    void acceptResults(){
        state.found=results;changed=false;
        state.completedScan=completed;
        published.found=results;published.completedScan=completed;
        PostMessageW(owner,updated,0,0);
    }
    struct Selection{Text id;Endpoint device;bool pair;};
    std::optional<Selection> selection;
    Text code,forgetId;
    // Только поток TLS удаляет запись: сохранение обновлённого адреса
    // не может заново создать файл после подтверждённого удаления.
    bool forgetPending(){
        if(forgetId.empty())return false;
        Text id;id.swap(forgetId);
        bool active=id==state.id;
        try{
            require(state.saved.contains(id));
            eraseProfile(folder(),id);
        }catch(...){PostMessageW(owner,forgetResult,FALSE,0);return false;}
        state.saved.erase(id);
        if(selection && selection->id==id)selection.reset();
        if(active){
            for(auto& cmd:queue)cmd.pulse.complete();
            queue.clear();code.clear();
            state.id.clear();state.pairedFrom.clear();state.device={};state.remote={};
            state.phase=Phase::idle;state.detail.clear();
        }
        published=state;
        PostMessageW(owner,updated,0,0);
        PostMessageW(owner,forgetResult,TRUE,0);
        return active;
    }
    struct Command{Text id;int key,target;display::Pulse pulse;ULONGLONG time;};
    std::deque<Command> queue;
    void publish(){
        std::lock_guard lock(guard);
        published=state;PostMessageW(owner,updated,0,0);
    }
    void browse(std::stop_token stop){
        winrt::init_apartment();
        webos::Network network;
        while(!stop.stop_requested()){
            std::unique_lock lock(guard);
            signal.wait_for(lock,std::chrono::seconds(45),[&]{return stop.stop_requested()||scanRequested;});
            if(stop.stop_requested())return;
            auto ticket=requested;requested=0;
            scanRequested=false;lock.unlock();
            auto list=discover(ticket!=0);
            if(ticket && !stop.stop_requested()){
                try{supplement(list);}catch(...){} // mDNS доступен и без NLM.
            }
            lock.lock();
            if(ticket)completed=ticket;
            results=std::move(list);changed=true;signal.notify_all();
        }
    }
    void load(){
        std::error_code error;
        for(auto& file:std::filesystem::directory_iterator(folder(),error)){
            auto id=L"gtv:"+file.path().stem().wstring();
            if(file.path().extension()!=L".dpapi" || !validId(id))continue;
            try{
                Message data{store(id).load()};
                state.saved[id]=endpoint(data);
                SecureZeroMemory(data.data.data(),data.data.size());
            }catch(...){} // Повреждение одного профиля не мешает остальным.
        }
    }
    void restoreAddress(){
        // Имя mDNS служит только подсказкой для поиска нового IP. Право
        // отправки команд по-прежнему определяется закреплённым ключом.
        auto& current=state.device;
        if(current.name.empty() || current.name==L"Google TV")return;
        Text candidate;
        for(auto& d:state.found)if(d.name==current.name){
            if(!candidate.empty())return;
            candidate=d.ip;
        }
        if(!candidate.empty())current.ip=candidate;
    }
    void exchange(Channel& channel,unsigned sendTag,Bytes payload,unsigned expect){
        channel.sendFrame(pairing(sendTag,payload));
        auto end=GetTickCount64()+6000;
        while(GetTickCount64()<end){
            {
                std::lock_guard lock(guard);
                require(!selection);
            }
            if(auto msg=channel.poll(150)){
                require(msg->value(1)==2 && msg->value(2)==200 && msg->get(expect).has_value());return;
            }
        }
        throw std::runtime_error("pair timeout");
    }
    void pair(std::stop_token stop){
        Identity client;client.open();Channel channel;channel.open(state.device.ip,client,{});
        // Если DHCP сменил адрес уже известного ТВ, его ключ позволяет
        // восстановить привязку без нового PIN. Явное повторное сопряжение
        // по прежнему адресу оставляем доступным для отозванного ключа.
        auto known=identifier(digest(channel.server));
        if(state.saved.contains(known) && state.saved[known].ip!=state.device.ip){
            state.pairedFrom=state.id;
            state.id=known;
            state.device.name=state.saved[known].name;
            publish();return;
        }
        exchange(channel,10,block(1,"atvremote")+block(2,"Jarvis Display Control"),11);
        auto format=block(1,integer(1,3)+integer(2,6));
        exchange(channel,20,format+integer(3,1),20);
        exchange(channel,30,format+integer(2,1),31);
        state.phase=Phase::code;state.detail=L"Введите код с экрана ТВ";publish();
        Text entered;
        {
            std::unique_lock lock(guard);
            // Удаление другого сохранённого ТВ не должно ждать истечения
            // срока ввода кода или прерывать текущее сопряжение.
            auto deadline=std::chrono::steady_clock::now()+std::chrono::seconds(90);
            while(signal.wait_until(lock,deadline,[&]{
                return !code.empty()||selection||!forgetId.empty()||stop.stop_requested();
            })){
                if(forgetPending())return;
                if(!code.empty()||selection||stop.stop_requested())break;
            }
            if(stop.stop_requested()||selection)return;
            entered.swap(code);
        }
        require(!entered.empty());
        auto token=proof(client.cert.publicParts(),channel.server,entered);
        SecureZeroMemory(entered.data(),entered.size()*sizeof(wchar_t));
        exchange(channel,40,block(1,token),41);
        auto pin=digest(channel.server);
        for(auto& found:state.found)if(found.ip==state.device.ip)state.device.name=found.name;
        auto key=client.serialize();persist(state.device,pin,key);
        SecureZeroMemory(key.data(),key.size());
        state.pairedFrom=state.id;
        state.id=identifier(pin);state.saved[state.id]=state.device;
        state.phase=Phase::connecting;state.detail=L"Сопряжение подтверждено";publish();
    }
    void session(std::stop_token stop,bool explicitAddress){
        if(!explicitAddress && state.device.ip==state.saved.at(state.id).ip)restoreAddress();
        Message profile{store(state.id).load()};
        auto pin=profile.get(3).value_or(""),key=profile.get(4).value_or("");
        require(pin.size()==32 && identifier(pin)==state.id && !key.empty());
        Identity client;client.open(key);
        SecureZeroMemory(profile.data.data(),profile.data.size());
        Channel channel;channel.open(state.device.ip,client,pin);
        if(state.device.name==L"Google TV")
            for(auto& d:state.found)if(d.ip==state.device.ip)state.device.name=d.name;
        if(state.saved[state.id].ip!=state.device.ip || state.saved[state.id].name!=state.device.name){
            persist(state.device,pin,key);state.saved[state.id]=state.device;
        }
        SecureZeroMemory(key.data(),key.size());
        auto& remote=state.remote;
        auto deadline=GetTickCount64()+10000;
        std::optional<Command> adjustment;
        auto finish=[&]{if(adjustment)adjustment->pulse.complete();adjustment.reset();};
        try{
            while(!stop.stop_requested()){
                std::optional<Command> cmd;
                {
                    std::lock_guard lock(guard);
                    if(forgetPending() || selection)break;
                    if(changed)acceptResults();
                    if(!queue.empty()){cmd=queue.front();queue.pop_front();}
                }
                auto now=GetTickCount64();
                require(now<deadline);
                if(adjustment && (now>adjustment->time+1800 || adjustment->pulse.cancelled()))finish();
                if(cmd){
                    if(!remote.active || cmd->id!=state.id || cmd->pulse.cancelled() || now>cmd->time+700)cmd->pulse.complete();
                    else{
                        finish();
                        if(cmd->target>=0 && remote.volume()){
                            adjustment=cmd;
                            adjustment->target=(cmd->target*remote.maximum+50)/100;
                            if(adjustment->target==remote.level)finish();
                            else channel.sendFrame(button(adjustment->target>remote.level?24:25));
                        }else{
                            cmd->pulse.complete();
                            if(cmd->key>0)channel.sendFrame(button(cmd->key));
                        }
                    }
                }
                auto packet=channel.poll(35);
                if(!packet)continue;
                auto previous=remote.level;
                auto reply=remote.accept(*packet);
                if(!reply.empty())channel.sendFrame(reply);
                if(!remote.active)continue;
                deadline=GetTickCount64()+20000;
                state.phase=Phase::online;
                state.detail=remote.power==false?L"Режим ожидания":L"Подключено · Google TV";
                if(adjustment && packet->get(50)){
                    auto target=adjustment->target;
                    // Прекращаем цепочку, если телевизор не подтвердил шаг,
                    // достиг цели или значение изменилось в другую сторону.
                    if(adjustment->pulse.cancelled() || !remote.volume() ||
                       (target>previous?remote.level<=previous||remote.level>=target:remote.level>=previous||remote.level<=target))
                        finish();
                    else channel.sendFrame(button(target>remote.level?24:25));
                }
                if(packet->get(40)||packet->get(50))publish();
            }
        }catch(...){finish();throw;}
        finish();
    }
    void run(std::stop_token stop){
        webos::Network network;
        load();
        // Восстанавливаем единственный доверенный пульт независимо от назначения
        // горячих клавиш. Явный выбор пользователя всегда имеет приоритет.
        {
            std::lock_guard lock(guard);
            if(!selection && state.saved.size()==1)
                selection=Selection{state.saved.begin()->first,{},false};
        }
        publish();
        ULONGLONG retry=0;
        while(!stop.stop_requested()){
            bool pairingNow=false,explicitAddress=false;
            {
                std::unique_lock lock(guard);
                forgetPending();
                if(changed){acceptResults();
                    if(state.phase==Phase::offline && !results.empty())retry=GetTickCount64();
                }
                if(selection){
                    auto next=*selection;selection.reset();code.clear();
                    state.id=next.id;state.device=next.device;state.pairedFrom.clear();
                    if(state.saved.contains(state.id) && next.device.ip.empty())state.device=state.saved[state.id];
                    explicitAddress=!next.device.ip.empty();
                    pairingNow=next.pair;retry=0;
                }else if(!validId(state.id)||GetTickCount64()<retry){
                    signal.wait_for(lock,std::chrono::seconds(1),[&]{return selection||!forgetId.empty()||changed||stop.stop_requested();});continue;
                }
                for(auto& cmd:queue)cmd.pulse.complete();
                queue.clear();
            }
            state.remote={};state.phase=Phase::connecting;state.detail=L"Подключение…";publish();
            try{
                if(pairingNow){pair(stop);continue;}
                require(state.saved.contains(state.id));
                session(stop,explicitAddress);
                continue;
            }catch(const PinMismatch&){
                state.phase=Phase::error;state.detail=L"Ключ ТВ изменился · проверьте адрес";
                retry=UINT64_MAX;
            }catch(...){
                bool entered=state.phase==Phase::code;
                state.phase=pairingNow?Phase::error:Phase::offline;
                state.detail=pairingNow?(entered?L"Проверьте код":L"Ошибка сопряжения · повторите"):L"Нет связи · повтор через 15 с";
                retry=pairingNow?UINT64_MAX:GetTickCount64()+15000;
            }
            state.remote={};publish();
        }
    }
public:
    void start(HWND window,Text selected){
        owner=window;
        if(validId(selected))select(selected,{});
        scanner=std::jthread([this](std::stop_token stop){try{browse(stop);}catch(...){}});
        worker=std::jthread([this](std::stop_token stop){try{run(stop);}catch(...){}});
    }
    void stop(){
        scanner.request_stop();worker.request_stop();signal.notify_all();
        if(scanner.joinable())scanner.join();
        if(worker.joinable())worker.join();
    }
    ~Gateway(){stop();}
    Snapshot read(){std::lock_guard lock(guard);return published;}
    void forget(const Text& id){
        std::lock_guard lock(guard);
        forgetId=id;signal.notify_all();
    }
    void scan(){std::lock_guard lock(guard);scanRequested=true;signal.notify_all();}
    unsigned search(){
        std::lock_guard lock(guard);
        requested=++sequence;scanRequested=true;signal.notify_all();return requested;
    }
    void select(Text id,Endpoint device,bool pairNow=false){
        std::lock_guard lock(guard);selection=Selection{id,device,pairNow};signal.notify_all();
    }
    void confirm(Text digits){
        std::lock_guard lock(guard);if(published.phase==Phase::code)code=digits;signal.notify_all();
    }
    bool send(const Text& id,int key,int target=-1,display::Pulse pulse={}){
        std::lock_guard lock(guard);
        if(!published.online() || id!=published.id || selection || queue.size()>=8)return false;
        queue.push_back({id,key,target,pulse,GetTickCount64()});return true;
    }
};
}
