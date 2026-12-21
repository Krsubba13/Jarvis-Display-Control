#include <windows.h>
#include <string>

// Поддерживаем ранее созданные ярлыки. Панель, значок и обработчики
// клавиш создаёт исключительно JarvisDisplayControl.exe.
int WINAPI wWinMain(HINSTANCE,HINSTANCE,PWSTR arguments,int) {
    wchar_t file[32768]{};
    auto size=GetModuleFileNameW(nullptr,file,32768);
    if(!size || size>=32768) return 1;
    std::wstring path(file);
    path.resize(path.find_last_of(L'\\')+1);
    path+=L"JarvisDisplayControl.exe";
    std::wstring command=L"\""+path+L"\"";
    if(std::wstring(arguments)==L"--background") command+=L" --background";
    STARTUPINFOW startup{};
    startup.cb=sizeof(startup);
    PROCESS_INFORMATION process{};
    if(!CreateProcessW(path.c_str(),command.data(),nullptr,nullptr,FALSE,0,nullptr,nullptr,&startup,&process)) return 2;
    CloseHandle(process.hThread);
    CloseHandle(process.hProcess);
    return 0;
}
