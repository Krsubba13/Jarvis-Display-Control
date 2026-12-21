#include "monitor_gateway.hpp"
#include <iostream>
using namespace monitor;
int main(int argc,char** argv){
    Gateway gateway;
    gateway.scan();
    for(auto d:gateway.devices()) {
        std::wcout<<d.maker<<L" "<<d.model<<L" EDID="<<(d.id.find(L"DISPLAY\\")==Text::npos)<<std::endl;
        for(auto& [key,v]:d.values) std::wcout<<std::hex<<int(key)<<std::dec<<L"="<<v.raw<<L"/"<<v.maximum<<std::endl;
        for(auto input:d.inputs) std::wcout<<L"input "<<input<<std::endl;
        if(argc!=2 || std::string_view(argv[1])!="--write" || d.model.find(L"ULTRAGEAR")==Text::npos) continue;
        for(auto key:{Feature::brightness,Feature::contrast,Feature::volume,Feature::mute}) {
            if(!d.get(key)) continue;
            int start=*d.get(key);
            int next=key==Feature::mute ? 3-start : start>=5 ? start-5 : start+5;
            auto actual=gateway.set(d.id,key,next);
            auto restored=gateway.set(d.id,key,start);
            std::wcout<<L"Before "<<start<<L" test "<<actual.value_or(-1)<<L" restore "<<restored.value_or(-1)<<std::endl;
            if(!restored || *restored!=start) return 1;
        }
    }
    return gateway.devices().empty();
}
