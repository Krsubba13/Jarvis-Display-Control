#pragma once
#include "worker.hpp"
#include "monitor_worker.hpp"
#include "hotkeys.hpp"
#include "google_gateway.hpp"

namespace display {
using monitor::Feature;
enum class Link { online, pending, offline, error };
struct Entry {
    Text id, title;
    bool available;
    Text connection{};
    Link link=Link::offline;
};
inline bool isMonitor(const Text& id) { return id.starts_with(L"ddc:"); }

// Единая точка маршрутизации для панели и ядра. Список — снимок, операции
// асинхронны. Обновления webOS и DDC приходят независимо через очередь Win32.
class DeviceManager {
public:
    google_tv::Gateway google;
    google_tv::Snapshot android;
    webos::Worker tv;
    monitor::Worker ddc;
    std::vector<monitor::Device> monitors;
    webos::Snapshot television;
    bool scanning=true;
    std::map<Text,Text> known;
    std::set<Text> faults;
    // Пока открыт процесс, фоновое объявление не возвращает удалённый ТВ
    // в основной список. Явный поиск остаётся доступен для сопряжения.
    std::set<Text> dismissed;
    void forgetCached(const Text& id){
        known.erase(id);faults.erase(id);
        if(webos::validId(id))dismissed.insert(id);
    }
    // Имена оставляем в списке при потере связи, но не считаем их
    // доказательством доступности и не используем для адресации команд.
    void rememberNames() {
        for(auto& d:monitors) known[d.id]=d.model;
        for(auto& d:televisions()) known[d.uuid]=(d.name.empty()?L"LG webOS":d.name)+L" "+d.model;
    }
    Link status(const Text& id) const {
        if(id.empty()) return Link::offline;
        if(google_tv::isGoogle(id)){
            if(android.id!=id)return Link::offline;
            if(android.online())return Link::online;
            if(android.phase==google_tv::Phase::error)return Link::error;
            return android.phase==google_tv::Phase::offline?Link::offline:Link::pending;
        }
        if(isMonitor(id)) {
            if(scanning) return Link::pending;
            auto d=screen(id);
            if(!d) return Link::offline;
            if(faults.contains(id)) return Link::error;
            return d->values.empty()?Link::offline:Link::online;
        }
        if(television.device.uuid==id) {
            if(television.failed) return Link::error;
            if(television.online) return Link::online;
            if(television.connecting) return Link::pending;
            return Link::offline;
        }
        // У невыбранного ТВ доступность подтверждается свежим HELLO.
        for(auto& d:television.devices) if(d.uuid==id && GetTickCount64()-television.discoveryTime<45000)
            return Link::online;
        return television.connecting?Link::pending:Link::offline;
    }
    void start(HWND window,Text target={}) { google.start(window,target); ddc.start(window); tv.start(window); }
    void stop() { google.stop(); ddc.stop(); tv.stop(); }
    void rescan() { google.scan(); scanning=true; ddc.post({monitor::Operation::scan}); tv.post({webos::Task::scan}); }
    const monitor::Device* screen(const Text& id) const {
        for(auto& d:monitors) if(d.id==id) return &d;
        return nullptr;
    }
    std::vector<webos::Device> televisions() const {
        auto list=television.devices;
        auto& current=television.device;
        if(!current.uuid.empty() && std::none_of(list.begin(),list.end(),[&](auto& t){return t.uuid==current.uuid;}))
            list.push_back(current);
        return list;
    }
    // Не выбираем произвольно из двух одинаковых UltraGear.
    bool defaults(Preferences& settings) const {
        if(settings.brightness!=L"ultragear") return false;
        Text candidate;
        for(auto& d:monitors) {
            Text upper=d.model;
            std::transform(upper.begin(),upper.end(),upper.begin(),towupper);
            if(upper.find(L"ULTRAGEAR")==Text::npos || !d.get(Feature::brightness)) continue;
            if(!candidate.empty()) return false;
            candidate=d.id;
        }
        if(candidate.empty()) return false;
        settings.brightness=candidate;
        return true;
    }
    std::vector<Entry> list(std::optional<Feature> feature={}) const {
        std::vector<Entry> items;
        for(auto& d:monitors) {
            if(feature && !d.get(*feature)) continue;
            Text title=d.model;
            if(!d.maker.empty() && !title.starts_with(d.maker)) title=d.maker+L" · "+title;
            auto state=status(d.id);
            Text transport=d.values.empty()?L"DDC/CI недоступен":L"DDC/CI";
            if(auto input=d.get(Feature::input)) transport+=L" · "+monitor::inputName(*input);
            items.push_back({d.id,title,state==Link::online,transport,state});
        }
        for(auto& d:televisions()) {
            bool current=d.uuid==television.device.uuid;
            if(feature==Feature::brightness && (!current || !television.writable)) continue;
            if(feature==Feature::volume && current && !television.state.volume) continue;
            if(feature && !current) {
                std::error_code error;
                if(!std::filesystem::exists(webos::storageDirectory()/(d.uuid+L".dpapi"),error)) continue;
            }
            auto state=status(d.uuid);
            Text title=(d.name.empty()?L"LG webOS":d.name)+L" "+d.model;
            items.push_back({d.uuid,title,state==Link::online,(d.secure?L"webOS · WSS · ":L"webOS · WS · ")+d.ip,state});
        }
        for(auto& [id,d]:android.saved){
            bool online=android.id==id && android.online();
            if(feature && (*feature!=Feature::volume || !online || !android.remote.volume()))continue;
            auto title=d.name.empty()?Text(L"Google TV"):d.name;
            if(online && !android.remote.model.empty() && title.find(android.remote.model)==Text::npos)
                title+=L" · "+android.remote.model;
            items.push_back({id,title,online,L"Google TV · "+d.ip,status(id)});
        }
        if(!feature)for(auto& d:android.found){
            if(std::any_of(android.saved.begin(),android.saved.end(),[&](auto& pair){return pair.second.ip==d.ip;}))continue;
            auto id=google_tv::pendingId(d);
            items.push_back({id,d.name,false,L"Google TV · "+d.ip,Link::pending});
        }
        if(!feature) for(auto& [id,title]:known)
            if(std::none_of(items.begin(),items.end(),[&](const auto& entry){return entry.id==id;}))
                items.push_back({id,title,false,isMonitor(id)?L"DDC/CI":L"webOS",status(id)});
        std::erase_if(items,[&](auto& entry){return dismissed.contains(entry.id);});
        return items;
    }
    // При недоступности возвращаем отказ без поиска запасного адресата.
    bool submit(const Text& id,Feature feature,int value,bool relative=false,Pulse pulse={}) {
        if(isMonitor(id)) {
            auto d=screen(id);
            if(!d || !d->get(feature)) return false;
            ddc.post({monitor::Operation::write,id,feature,value,relative,pulse});
            return true;
        }
        if(google_tv::isGoogle(id)){
            if(android.id!=id || !android.online() || !(android.remote.features&64))return false;
            if(feature==Feature::mute){
                if(!relative && (!android.remote.mute || *android.remote.mute==bool(value)))return false;
                return google.send(id,164,-1,pulse);
            }
            if(feature!=Feature::volume)return false;
            if(!android.remote.volume())return relative && value && google.send(id,value>0?24:25,-1,pulse);
            int target=relative?std::clamp(android.remote.percent()+value,0,100):value;
            return target>=0 && target<=100 && google.send(id,0,target,pulse);
        }
        if(!webos::validId(id)) return false;
        for(auto& d:televisions()) if(d.uuid==id) {
            using namespace webos;
            Action action;
            if(feature==Feature::brightness) action=Action::brightness;
            else if(feature==Feature::volume) action=Action::volume;
            else if(feature==Feature::mute) action=Action::mute;
            else return false;
            if(!relative && id!=television.device.uuid) return false;
            tv.post({relative?Task::media:Task::change,d,action,value,{},pulse});
            return true;
        }
        return false;
    }
};
}
