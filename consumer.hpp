#pragma once
#include <windows.h>
#include <hidsdi.h>
#include <vector>
#include <map>
#include <algorithm>
#pragma comment(lib,"hid.lib")
#pragma comment(lib,"user32.lib")

namespace display {
// Только коллекция Consumer Control. Обычный текст и функциональные
// клавиши в рабочем приложении не запрашиваем. Fn часто обрабатывается
// микроконтроллером клавиатуры и не имеет самостоятельного события.
class Consumer {
    std::map<HANDLE,USAGE> pressed;
public:
    bool listen(HWND window) {
        pressed.clear();
        RAWINPUTDEVICE device{0x0c,1,RIDEV_INPUTSINK|RIDEV_DEVNOTIFY,window};
        return RegisterRawInputDevices(&device,1,sizeof(device)) != FALSE;
    }
    template<class Callback>
    void input(LPARAM event, Callback accept) {
        UINT bytes = 0;
        auto raw = reinterpret_cast<HRAWINPUT>(event);
        if (GetRawInputData(raw,RID_INPUT,nullptr,&bytes,sizeof(RAWINPUTHEADER)) != 0 ||
            bytes < offsetof(RAWINPUT,data.hid.bRawData) || bytes > 65536) return;
        std::vector<BYTE> buffer(bytes);
        const auto copied=GetRawInputData(raw,RID_INPUT,buffer.data(),&bytes,sizeof(RAWINPUTHEADER));
        if (copied!=buffer.size()) return;
        auto packet = reinterpret_cast<RAWINPUT*>(buffer.data());
        if (packet->header.dwType != RIM_TYPEHID) return;
        HANDLE source = packet->header.hDevice;
        UINT size = 0;
        if (GetRawInputDeviceInfoW(source,RIDI_PREPARSEDDATA,nullptr,&size) != 0 || !size) return;
        std::vector<BYTE> descriptor(size);
        if (GetRawInputDeviceInfoW(source,RIDI_PREPARSEDDATA,descriptor.data(),&size) == UINT(-1)) return;
        auto data = reinterpret_cast<PHIDP_PREPARSED_DATA>(descriptor.data());
        auto& hid = packet->data.hid;
        // Проверяем всю серию до обращения к первому отчёту. Деление исключает
        // переполнение при умножении количества отчётов на размер одного.
        const auto available=buffer.size()-offsetof(RAWINPUT,data.hid.bRawData);
        if (!hid.dwSizeHid || hid.dwCount>available/hid.dwSizeHid) return;
        for (DWORD i=0;i<hid.dwCount;++i) {
            USAGE usages[64]{};
            ULONG count = 64;
            if (HidP_GetUsages(HidP_Input,0x0c,0,usages,&count,data,
                reinterpret_cast<PCHAR>(hid.bRawData+i*hid.dwSizeHid),hid.dwSizeHid) != HIDP_STATUS_SUCCESS) continue;
            USAGE key = 0;
            for (ULONG j=0;j<count;++j) {
                auto u = usages[j];
                if (u==0x6f || u==0x70 || u==0xe9 || u==0xea || u==0xe2) key=u;
            }
            // Повторные отчёты удерживаемой кнопки не должны удваивать шаг.
            if(key!=pressed[source]) {
                if(pressed[source]) accept(pressed[source],false);
                if(key) accept(key,true);
            }
            pressed[source]=key;
        }
    }
};
}
