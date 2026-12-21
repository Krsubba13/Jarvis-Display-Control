#include <windows.h>
#include <iostream>
#pragma comment(lib,"user32.lib")
// Проверяем доступность обычных F1/F2 для приложений. Регистрацию
// снимаем сразу, не отправляя системных нажатий и не меняя настройки.
int main() {
    bool all=true;
    for(int key:{VK_F1,VK_F2}) {
        BOOL available=RegisterHotKey(nullptr,key,0,key);
        DWORD error=available?0:GetLastError();
        if(available) UnregisterHotKey(nullptr,key);
        std::cout<<"F"<<key-VK_F1+1<<" free="<<available<<" error="<<error<<std::endl;
        all=all && available;
    }
    return all?0:1;
}
