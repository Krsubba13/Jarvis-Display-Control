#pragma once
#include "consumer.hpp"
#include "repeat.hpp"
#include "configuration.hpp"
namespace display {

struct Route { Text id; int delta; };
// Маршрут не зависит от устройства, показанного в панели. Проверка
// существования производится исполнителем строго по зафиксированному ID.
inline Route route(const Preferences& settings, Media key) {
    if(!settings.enabled) return {};
    bool light=key==Media::brighter || key==Media::dimmer;
    Text id=light?settings.brightness:settings.volume;
    if(id==L"windows" || id==L"ultragear") return {};
    int delta=key==Media::mute ? 0 : key==Media::brighter || key==Media::louder ? settings.step : -settings.step;
    return {id,delta};
}
class Hotkeys {
    Consumer consumer;
    HWND owner{};
    int registered=0;
    bool listener=false;
    Repeater light,sound;
    void timer() {
        if(light.active() || sound.active()) SetTimer(owner,7,15,nullptr);
        else if(owner) KillTimer(owner,7);
    }
public:
    bool held() const { return light.active() || sound.active(); }
    void reset() {light.stop();sound.stop();timer();}
    void release() {
        reset();
        while(registered) UnregisterHotKey(owner,400+--registered);
        if(listener) {
            RAWINPUTDEVICE remove{0x0c,1,RIDEV_REMOVE,nullptr};
            RegisterRawInputDevices(&remove,1,sizeof(remove));
            listener=false;
        }
    }
    // Для звука используем только WM_HOTKEY. События HID громкости намеренно
    // игнорируются, иначе одно нажатие могло бы обработаться дважды.
    Text configure(HWND window,const Preferences& options) {
        release();
        owner=window;
        if(!options.enabled) return {};
        Text error;
        if(options.brightness!=L"windows" && options.brightness!=L"ultragear") {
            SYSTEM_POWER_STATUS power{};
            // Raw Input наблюдает, но не подавляет системную яркость ноутбука.
            // На системах с батареей сохраняем штатное управление.
            if(GetSystemPowerStatus(&power) && power.BatteryFlag!=255 && !(power.BatteryFlag&128))
                error=L"Яркостью управляет Windows";
            else if(!(listener=consumer.listen(window))) error=L"HID недоступен";
        }
        if(options.volume!=L"windows") {
            for(UINT key:{VK_VOLUME_UP,VK_VOLUME_DOWN,VK_VOLUME_MUTE}) {
                if(!RegisterHotKey(owner,400+registered,MOD_NOREPEAT,key)) {
                    while(registered) UnregisterHotKey(owner,400+--registered);
                    return L"Клавиши звука заняты";
                }
                ++registered;
            }
        }
        return error;
    }
    template<class Callback>
    void input(LPARAM event,Callback dispatch) {
        if(listener) consumer.input(event,[&](USAGE usage,bool down) {
            if(usage!=0x6f && usage!=0x70) return;
            auto key=usage==0x6f?Media::brighter:Media::dimmer;
            if(down) light.press(key,GetTickCount64(),dispatch);
            else if(light.current()==key) light.stop();
            timer();
        });
    }
    template<class Callback>
    void volume(WPARAM id,Callback dispatch) {
        // MOD_NOREPEAT оставляет первое нажатие. Отпускание VK проверяем
        // только при удержании, глобальный клавиатурный перехват не нужен.
        if(registered!=3 || id<400 || id>402) return;
        sound.stop();
        sound.press(id==400?Media::louder:id==401?Media::quieter:Media::mute,GetTickCount64(),dispatch);
        if(id==402) sound.stop();
        timer();
    }
    template<class Callback>
    void tick(Callback dispatch) {
        auto now=GetTickCount64();
        if(sound.active() && !(GetAsyncKeyState(sound.current()==Media::louder?VK_VOLUME_UP:VK_VOLUME_DOWN)&0x8000))
            sound.stop();
        light.tick(now,dispatch);
        sound.tick(now,dispatch);
        if(!light.active() && !sound.active()) timer();
    }
};
}
