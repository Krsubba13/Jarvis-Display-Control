#define NOMINMAX
#include "consumer.hpp"
#include <iostream>

display::Consumer consumer;
LRESULT CALLBACK probe(HWND window,UINT message,WPARAM w,LPARAM l) {
    if (message==WM_INPUT) consumer.input(l,[](USAGE key,bool down){
        std::cout << GetTickCount64() << (down?" DOWN ":" UP ") << "Consumer usage 0x" << std::hex << key << std::dec << std::endl;
    });
    return DefWindowProcW(window,message,w,l);
}
// Ограниченный сеанс диагностики. Ничего не перехватываем и не меняем.
// Для проверки различимости F1/F2 отслеживаем только две указанные клавиши.
int main() {
    WNDCLASSW cls{};
    cls.hInstance=GetModuleHandleW(nullptr);
    cls.lpfnWndProc=probe;
    cls.lpszClassName=L"JarvisConsumerTest";
    RegisterClassW(&cls);
    HWND window=CreateWindowW(cls.lpszClassName,L"",0,0,0,0,0,HWND_MESSAGE,nullptr,cls.hInstance,nullptr);
    if (!window || !consumer.listen(window)) return 1;
    std::cout<<"Consumer listener ready"<<std::endl;
    bool previous[2]{};
    auto end=GetTickCount64()+120000;
    while(GetTickCount64()<end) {
        MSG msg{};
        while(PeekMessageW(&msg,nullptr,0,0,PM_REMOVE)) DispatchMessageW(&msg);
        for(int i=0;i<2;++i) {
            bool down=(GetAsyncKeyState(VK_F1+i)&0x8000)!=0;
            if(down&&!previous[i]) std::cout<<"F"<<i+1<<std::endl;
            previous[i]=down;
        }
        Sleep(8);
    }
}
