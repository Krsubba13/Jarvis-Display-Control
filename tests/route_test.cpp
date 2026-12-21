#define NOMINMAX
#include "device_manager.hpp"
#include <iostream>

using namespace display;
// Проверяем тот же асинхронный путь, что у клавиш, без генерации
// искусственных событий клавиатуры или изменения громкости Windows.
int main(int argc,char** argv) {
    winrt::init_apartment();
    if(argc!=2 || std::string_view(argv[1])!="--write") return 2;
    DeviceManager manager;
    auto owner=CreateWindowW(L"STATIC",L"",0,0,0,0,0,HWND_MESSAGE,nullptr,GetModuleHandleW(nullptr),nullptr);
    manager.ddc.start(owner);
    auto receive=[&]() -> std::optional<int> {
        auto until=GetTickCount64()+15000;
        while(GetTickCount64()<until) {
            if(auto result=manager.ddc.take()) {
                manager.monitors=result->devices;
                return result->actual;
            }
            Sleep(30);
        }
        return {};
    };
    receive();
    Preferences settings;
    bool ok=manager.defaults(settings);
    if(ok) {
        auto id=settings.brightness;
        settings.volume=id;
        for(auto key:{Feature::brightness,Feature::volume,Feature::mute}) {
            auto device=manager.screen(id);
            if(!device || !device->get(key)) {ok=false;break;}
            int start=*device->get(key);
            Media event=key==Feature::mute?Media::mute:key==Feature::brightness?
                (start<=95?Media::brighter:Media::dimmer):(start<=95?Media::louder:Media::quieter);
            auto request=route(settings,event);
            if(!manager.submit(request.id,key,request.delta,true)) {ok=false;break;}
            auto actual=receive();
            auto expected=key==Feature::mute?3-start:start+request.delta;
            manager.ddc.post({monitor::Operation::write,id,key,start});
            auto restored=receive();
            std::cout<<"Initial="<<start<<" actual="<<actual.value_or(-1)<<" restored="<<restored.value_or(-1)<<std::endl;
            if(actual!=expected || restored!=start) {ok=false;break;}
        }
        manager.ddc.post({monitor::Operation::scan});
        receive();
        if(!manager.screen(id)) ok=false;
    }
    manager.ddc.stop();
    DestroyWindow(owner);
    return ok?0:1;
}
