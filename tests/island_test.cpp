#define NOMINMAX
#include "island_pipe.hpp"
using namespace display;
// Изолированный тест протокола. Рабочие потоки DDC и webOS не запускаются.
int main(int argc,char** argv){
    winrt::init_apartment();
    IslandPipe pipe;
    DeviceManager manager;manager.scanning=false;
    monitor::Device monitor{};
    monitor.id=L"ddc:test";monitor.model=L"Fixture";
    monitor.values[Feature::brightness]={50,100};
    monitor.values[Feature::input]={17,255};monitor.inputs={17,18};
    manager.monitors={monitor};
    auto list=pipe.process(manager,L"JDC/1\tLIST");
    if(list.find(L"display-1\tFixture\t1\t50")==Text::npos)return 1;
    for(auto invalid:{L"JDC/2\tLIST",L"JDC/1\tSET\tdisplay-1\tbrightness\t101",
        L"JDC/1\tSET\tdisplay-1\tinput\t19",L"JDC/1\tSET\tdisplay-1\tpower\t1"})
        if(pipe.process(manager,invalid)!=L"JDC/1\tERROR\n")return 2;
    if(pipe.process(manager,L"JDC/1\tSET\tdisplay-1\tbrightness\t45")!=list)return 3;
    if(argc==2&&(std::string_view(argv[1])=="--fixture"||std::string_view(argv[1])=="--read-only")){
        monitor::Gateway gateway;
        if(std::string_view(argv[1])=="--read-only"){
            gateway.scan();manager.monitors=gateway.devices();
            if(manager.monitors.empty())return 4;
        }
        auto owner=CreateWindowW(L"STATIC",L"",0,0,0,0,0,HWND_MESSAGE,nullptr,GetModuleHandleW(nullptr),nullptr);
        pipe.start(owner);
        auto end=GetTickCount64()+20000;
        while(GetTickCount64()<end){
            MSG msg{};
            if(PeekMessageW(&msg,owner,IslandPipe::request,IslandPipe::request,PM_REMOVE))pipe.dispatch(manager);
            Sleep(5);
        }
        pipe.stop();DestroyWindow(owner);
    }
    return 0;
}
