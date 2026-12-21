#define NOMINMAX
#include "device_manager.hpp"
#include <iostream>

using namespace display;
// Проверяем отмену повторов в реальной очереди DDC/CI. Вводим логическое
// нажатие без генерации событий Windows. После отпускания даём завершиться
// начатой операции и ещё раз читаем регистр через независимый опрос.
bool exercise(DeviceManager& manager,Preferences options,Feature feature,int duration) {
    auto id=options.brightness;
    auto d=manager.screen(id);
    if(!d || !d->get(feature)) {std::cout<<"Missing feature "<<int(feature)<<std::endl;return false;}
    int initial=*d->get(feature);
    bool up=initial<50;
    Media key=feature==Feature::brightness?(up?Media::brighter:Media::dimmer):(up?Media::louder:Media::quieter);
    Repeater repeat;
    int sent=0,actual=initial,confirmed=0;
    bool ok=true;
    auto start=GetTickCount64();
    auto send=[&](Media event,Pulse pulse) {
        auto r=route(options,event);
        if(!manager.submit(r.id,feature,r.delta,true,pulse)) {pulse.complete();ok=false;return;}
        std::cout<<" t+"<<GetTickCount64()-start;
        ++sent;
    };
    repeat.press(key,start,send);
    while(GetTickCount64()-start<DWORD(duration)) {
        repeat.tick(GetTickCount64(),send);
        Sleep(5);
    }
    repeat.stop();
    manager.ddc.post({monitor::Operation::poll,id});
    Sleep(900);
    auto drain=[&]{
        while(auto result=manager.ddc.take()) {
            manager.monitors=result->devices;
            std::cout<<" read="<<manager.screen(id)->get(feature).value_or(-1);
            if(result->command.operation!=monitor::Operation::write) continue;
            if(!result->actual || *result->actual!=actual+(up?5:-5)) ok=false;
            actual=result->actual.value_or(-1);
            ++confirmed;
        }
    };
    drain();
    manager.ddc.post({monitor::Operation::poll,id});
    Sleep(900);
    drain();
    auto current=manager.screen(id);
    if(!current || current->get(feature)!=actual) ok=false;
    std::optional<int> restore;
    for(int attempt=0;attempt<3 && restore!=initial;attempt++) {
        manager.ddc.post({monitor::Operation::write,id,feature,initial});
        for(int i=0;i<200;++i) {
        Sleep(25);
        if(auto r=manager.ddc.take()) {
            manager.monitors=r->devices;
            if(r->command.operation==monitor::Operation::write) {restore=r->actual;break;}
        }
        }
    }
    std::cout<<" sent="<<sent<<" confirmed="<<confirmed<<" start="<<initial<<" actual="<<actual<<" restored="<<restore.value_or(-1)<<std::endl;
    return ok && restore==initial && (duration<300?sent==1 && confirmed==1:confirmed>1);
}
int main(int argc,char** argv){
    if(argc!=2 || std::string_view(argv[1])!="--write") return 2;
    winrt::init_apartment();
    auto owner=CreateWindowW(L"STATIC",L"",0,0,0,0,0,HWND_MESSAGE,nullptr,GetModuleHandleW(nullptr),nullptr);
    DeviceManager manager;
    manager.ddc.start(owner);
    for(int i=0;i<400;++i) {
        if(auto scan=manager.ddc.take()){manager.monitors=scan->devices;break;}
        Sleep(25);
    }
    Preferences options;
    bool ok=manager.defaults(options);
    options.volume=options.brightness;
    for(auto feature:{Feature::brightness,Feature::volume})
        for(int duration:{60,850}) if(ok) ok=exercise(manager,options,feature,duration);
    manager.ddc.stop();
    DestroyWindow(owner);
    return ok?0:1;
}
