#define NOMINMAX
#include "device_manager.hpp"
#include <iostream>

using namespace display;
int main(int argc,char** argv) {
    winrt::init_apartment();
    auto file=std::filesystem::temp_directory_path()/L"JarvisDisplayTest"/L"test.json";
    Configuration config(file);
    if(argc==2 && std::string_view(argv[1])=="--read") {
        auto saved=config.load();
        if(saved.brightness!=L"ddc:test" || saved.volume!=L"windows" || saved.step!=7 || saved.panel!=L"ddc:test") return 1;
        std::filesystem::remove(file);
        std::cout<<"Restart configuration OK\n";
        return 0;
    }
    DeviceManager manager;
    monitor::Device sample{};
    sample.model=L"LG ULTRAGEAR";
    sample.id=L"ddc:test";
    sample.values[Feature::brightness]={50,100};
    manager.monitors={sample};
    Preferences settings;
    if(!manager.defaults(settings) || settings.brightness!=sample.id || settings.step!=5) return 2;
    if(!route(settings,Media::louder).id.empty() || route(settings,Media::dimmer).delta!=-5) return 3;
    manager.monitors.clear();
    if(manager.submit(settings.brightness,Feature::brightness,5,true)) return 4;
    auto different=sample;
    different.id=L"ddc:other";
    manager.monitors.push_back(different);
    if(manager.defaults(settings) || manager.submit(settings.brightness,Feature::brightness,5,true)) return 5;
    manager.monitors.push_back(sample);
    if(!manager.submit(settings.brightness,Feature::brightness,5,true)) return 6;
    settings.enabled=false;
    if(!route(settings,Media::brighter).id.empty()) return 7;
    settings.enabled=true;
    settings.step=7;
    settings.panel=sample.id;
    if(!config.save(settings)) return 8;
    if(monitor::parseInputs("vcp(10 12 60(11 12 0F 10) 62)").size()!=4) return 9;
    Hotkeys keys;
    settings.volume=sample.id;
    auto owner=CreateWindowW(L"STATIC",L"",0,0,0,0,0,HWND_MESSAGE,nullptr,GetModuleHandleW(nullptr),nullptr);
    auto error=keys.configure(owner,settings);
    std::cout << winrt::to_string(error) << std::endl;
    keys.release();
    DestroyWindow(owner);
    std::cout<<"Routing, reconnect and MCCS OK. Hotkey registration="<<(error.empty()?"OK":"conflict")<<"\n";
    return 0;
}

