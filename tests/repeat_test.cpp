#include "hotkeys.hpp"
#include <iostream>
using namespace display;
// Детерминированные проверки границ времени и задержанного ответа.
// Интервалы подаются вручную, загрузка ОС не влияет на результат.
int main() {
    for(auto key:{Media::brighter,Media::dimmer,Media::louder,Media::quieter,Media::mute}) {
        Repeater repeat;
        int n=0;
        Pulse pending;
        auto send=[&](Media, Pulse pulse){++n;pending=pulse;};
        repeat.press(key,0,send);
        repeat.press(key,1,send);
        repeat.stop();
        if(n!=1 || pending.cancelled()) return 1;
        pending.complete();
        repeat.tick(500,send);
        if(n!=1) return 2;
        repeat.press(key,1000,send);
        pending.complete();
        repeat.tick(1299,send);
        if(n!=2) return 3;
        repeat.tick(1300,send);
        if(key==Media::mute) {if(n!=2) return 4;continue;}
        if(n!=3) return 5;
        pending.complete();
        repeat.tick(1399,send);
        if(n!=3) return 6;
        repeat.tick(1400,send);
        repeat.tick(2000,send);
        if(n!=4) return 7;
        pending.complete();
        repeat.tick(2001,send);
        repeat.tick(2002,send);
        if(n!=5) return 8;
        repeat.stop();
        if(!pending.cancelled()) return 9;
        repeat.tick(3000,send);
        if(n!=5) return 10;
    }
    std::cout<<"Tap, 300/100 ms, release, cancellation, slow device, mute OK\n";
}
