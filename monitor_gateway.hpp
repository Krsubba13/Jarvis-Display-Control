#pragma once
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include "repeat.hpp"
#include <physicalmonitorenumerationapi.h>
#include <lowlevelmonitorconfigurationapi.h>
#include <string>
#include <vector>
#include <map>
#include <algorithm>
#include <optional>
#include <sstream>
#include <memory>
#pragma comment(lib,"dxva2.lib")
#pragma comment(lib,"advapi32.lib")
#pragma comment(lib,"user32.lib")

namespace monitor {
using Text=std::wstring;
enum class Feature : BYTE { brightness=0x10, contrast=0x12, volume=0x62, mute=0x8d, input=0x60 };
struct Value {
    DWORD raw=0, maximum=0;
    int percent() const { return maximum ? MulDiv(int(raw),100,int(maximum)) : 0; }
};
struct Device {
    Text id, model, maker;
    std::map<Feature,Value> values;
    std::vector<int> inputs;
    std::optional<int> get(Feature key) const {
        auto i=values.find(key);
        if(i==values.end()) return {};
        return key==Feature::mute || key==Feature::input ? int(i->second.raw) : i->second.percent();
    }
};

// Идентификатор составляется из кода производителя, модели и серийного
// номера EDID. При отсутствии серийного номера используем идентификатор PnP,
// который может измениться при переносе кабеля на другой порт.
inline Device identity(Text path) {
    Device out;
    if(!path.starts_with(L"\\\\?\\")) return out;
    path.erase(0,4);
    auto tail=path.find(L"#{");
    if(tail==Text::npos) return out;
    path.resize(tail);
    std::replace(path.begin(),path.end(),L'#',L'\\');
    out.id=L"ddc:"+path;
    auto registry=L"SYSTEM\\CurrentControlSet\\Enum\\"+path+L"\\Device Parameters";
    BYTE edid[4096]{};
    DWORD size=sizeof(edid);
    if(RegGetValueW(HKEY_LOCAL_MACHINE,registry.c_str(),L"EDID",RRF_RT_REG_BINARY,nullptr,edid,&size) || size<128)
        return out;
    int vendor=(edid[8]<<8)|edid[9];
    for(int shift:{10,5,0}) out.maker+=wchar_t(L'A'-1+((vendor>>shift)&31));
    Text product=out.maker+L"-"+std::to_wstring(edid[10]+256*edid[11]);
    Text serial;
    for(int pos=54;pos<=108;pos+=18) {
        if(edid[pos]||edid[pos+1]) continue;
        Text text;
        for(int p=pos+5;p<pos+18 && edid[p]>=32 && edid[p]<127;++p) text+=wchar_t(edid[p]);
        while(!text.empty() && text.back()==L' ') text.pop_back();
        if(edid[pos+3]==0xfc) out.model=text;
        if(edid[pos+3]==0xff) serial=text;
    }
    DWORD number=0;
    memcpy(&number,edid+12,4);
    if(number && number!=MAXDWORD) serial+=L"-"+std::to_wstring(number);
    if(serial.find_first_not_of(L"0 ")==Text::npos) serial.clear();
    if(!serial.empty()) out.id=L"ddc:"+product+L":"+serial;
    if(out.maker==L"GSM") out.maker=L"LG";
    if(out.model.empty()) out.model=product;
    return out;
}

// Поддержку дискретных источников определяем по списку VCP 60 из MCCS.
// Числовой максимум регистра не задаёт перечень существующих разъёмов.
inline std::vector<int> parseInputs(std::string caps) {
    std::transform(caps.begin(),caps.end(),caps.begin(),[](unsigned char c){return char(tolower(c));});
    auto start=caps.find("vcp(");
    if(start==caps.npos) return {};
    int depth=1;
    for(auto i=start+4;i<caps.size() && depth;i++) {
        if(depth==1 && caps.compare(i,2,"60")==0 && (i==start+4 || caps[i-1]==')' || isspace((unsigned char)caps[i-1]))) {
            auto open=caps.find_first_not_of(" \t",i+2);
            if(open==caps.npos || caps[open]!='(') return {};
            auto end=caps.find(')',open+1);
            if(end==caps.npos) return {};
            std::istringstream input(caps.substr(open+1,end-open-1));
            std::vector<int> result;
            int value;
            while(input>>std::hex>>value) if(value>0 && value<256) result.push_back(value);
            return result;
        }
        if(caps[i]=='(') ++depth;
        if(caps[i]==')') --depth;
    }
    return {};
}
inline Text inputName(int value) {
    switch(value) {
    case 1:return L"VGA 1";
    case 2:return L"VGA 2";
    case 3:return L"DVI 1";
    case 4:return L"DVI 2";
    case 15:return L"DisplayPort 1";
    case 16:return L"DisplayPort 2";
    case 17:return L"HDMI 1";
    case 18:return L"HDMI 2";
    default:return L"Вход "+std::to_wstring(value);
    }
}

class Gateway {
    // Физические дескрипторы не передаются в GUI. Каждый принадлежит
    // одному потоку и закрывается при перестроении топологии.
    struct Screen {
        Device data;
        std::vector<Feature> supported;
        HANDLE handle=nullptr;
        ~Screen(){ if(handle) DestroyPhysicalMonitor(handle); }
        bool read(Feature key) {
            Value v;
            MC_VCP_CODE_TYPE type{};
            if(!GetVCPFeatureAndVCPFeatureReply(handle,BYTE(key),&type,&v.raw,&v.maximum) ||
                type!=MC_SET_PARAMETER) return false;
            if(key==Feature::mute) { if(v.raw!=1 && v.raw!=2) return false; }
            else if(key==Feature::input) { if(!v.raw || v.raw>255) return false; }
            else if(!v.maximum || v.maximum>65535 || v.raw>v.maximum) return false;
            data.values[key]=v;
            return true;
        }
    };
    std::vector<std::unique_ptr<Screen>> screens;
    void add(HMONITOR logical) {
        MONITORINFOEXW info{};
        info.cbSize=sizeof(info);
        DWORD count=0;
        if(!GetMonitorInfoW(logical,&info) || !GetNumberOfPhysicalMonitorsFromHMONITOR(logical,&count) || !count) return;
        std::vector<PHYSICAL_MONITOR> physical(count);
        if(!GetPhysicalMonitorsFromHMONITOR(logical,count,physical.data())) return;
        for(DWORD i=0;i<count;++i) {
            auto screen=std::make_unique<Screen>();
            screen->handle=physical[i].hPhysicalMonitor;
            DISPLAY_DEVICEW dd{};
            dd.cb=sizeof(dd);
            if(!EnumDisplayDevicesW(info.szDevice,i,&dd,EDD_GET_DEVICE_INTERFACE_NAME)) continue;
            auto& data=screen->data;
            data=identity(dd.DeviceID);
            if(data.id.empty()) continue;
            if(data.model.empty()) data.model=physical[i].szPhysicalMonitorDescription;
            for(auto key:{Feature::brightness,Feature::contrast,Feature::volume,Feature::mute,Feature::input})
                if(screen->read(key)) screen->supported.push_back(key);
            DWORD length=0;
            if(data.get(Feature::input) && GetCapabilitiesStringLength(screen->handle,&length) && length && length<=65536) {
                std::string caps(length,0);
                if(CapabilitiesRequestAndCapabilitiesReply(screen->handle,caps.data(),length)) data.inputs=parseInputs(caps);
            }
            screens.push_back(std::move(screen));
        }
    }
    Screen* find(const Text& id) {
        Screen* target=nullptr;
        for(auto& screen:screens) if(screen->data.id==id) {
            if(target) return nullptr; // Не направляем команду при совпадении идентификаторов.
            target=screen.get();
        }
        return target;
    }
public:
    void scan() {
        screens.clear();
        EnumDisplayMonitors(nullptr,nullptr,[](HMONITOR h,HDC,LPRECT,LPARAM p)->BOOL {
            try { reinterpret_cast<Gateway*>(p)->add(h); } catch(...) {return FALSE;}
            return TRUE;
        },reinterpret_cast<LPARAM>(this));
    }
    std::vector<Device> devices() {
        std::vector<Device> result;
        for(auto& s:screens) {
            auto d=s->data;
            if(!find(d.id)) { d.values.clear(); d.inputs.clear(); }
            result.push_back(std::move(d));
        }
        return result;
    }
    bool refresh(const Text& id) {
        auto screen=find(id);
        if(!screen) return false;
        // Если чтение временно потеряло отдельный регистр, следующий
        // опрос должен снова проверить ранее подтверждённую возможность.
        for(auto key:screen->supported) {
            if(screen->read(key)) continue;
            Sleep(50);
            if(!screen->read(key)) screen->data.values.erase(key);
        }
        return !screen->data.values.empty();
    }
    // Перед записью повторно читаем диапазон. После записи принимаем
    // только аппаратное подтверждение, включая округление шкалы MCCS.
    std::optional<int> set(const Text& id,Feature key,int value,bool relative=false,display::Pulse pulse={}) {
        auto s=find(id);
        if(!s) return {};
        // DDC может кратковременно вернуть ошибку при параллельном опросе.
        // Повторяем только чтение, повторную запись без подтверждения исключаем.
        if(!s->read(key)) { Sleep(45); if(!s->read(key)) return {}; }
        auto current=s->data.values.at(key);
        DWORD raw=0;
        if(key==Feature::input) {
            auto& allowed=s->data.inputs;
            if(std::find(allowed.begin(),allowed.end(),value)==allowed.end()) return {};
            raw=DWORD(value);
        } else if(key==Feature::mute) {
            if(relative) value=current.raw==1?2:1;
            if(value!=1 && value!=2) return {};
            raw=DWORD(value);
        } else {
            if(relative) value=std::clamp(current.percent()+value,0,100);
            if(value<0 || value>100) return {};
            raw=DWORD(MulDiv(value,int(current.maximum),100));
        }
        // Кнопка могла быть отпущена, пока монитор отвечал на чтение.
        if(pulse.cancelled()) return {};
        if(raw==current.raw) return s->data.get(key);
        if(!SetVCPFeature(s->handle,BYTE(key),raw)) return {};
        for(int attempt=0;attempt<3;attempt++) {
            Sleep(attempt==0 ? 35 : 70);
            if(s->read(key) && s->data.values.at(key).raw==raw) return s->data.get(key);
        }
        return {};
    }
};
}
