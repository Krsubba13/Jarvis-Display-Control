#pragma once
#include <windows.h>
#include <string>
#pragma comment(lib, "advapi32.lib")

namespace launcher {
// Изменяем только собственную запись текущего пользователя, без повышения
// привилегий. Путь заключён в кавычки на случай пробелов в имени каталога.
constexpr auto path = L"Software\\Microsoft\\Windows\\CurrentVersion\\Run";
constexpr auto name = L"Jarvis Display Control";
// Переносим автозапуск только если пользователь ранее включал его
// для прежнего приложения в этом же каталоге.
inline bool enabled() {
    DWORD bytes = 0;
    return RegGetValueW(HKEY_CURRENT_USER, path, name, RRF_RT_REG_SZ, nullptr, nullptr, &bytes) == ERROR_SUCCESS;
}
inline bool change(bool enable) {
    if (!enable) return RegDeleteKeyValueW(HKEY_CURRENT_USER, path, name) == ERROR_SUCCESS;
    wchar_t file[32768];
    auto size = GetModuleFileNameW(nullptr, file, 32768);
    if (!size || size >= 32768) return false;
    auto command = std::wstring(L"\"") + file + L"\" --background";
    return RegSetKeyValueW(HKEY_CURRENT_USER, path, name, REG_SZ, command.c_str(),
        static_cast<DWORD>((command.size() + 1) * sizeof(wchar_t))) == ERROR_SUCCESS;
}

inline void migrate() {
    wchar_t command[32768]{}, file[32768]{};
    DWORD bytes=sizeof(command);
    if(RegGetValueW(HKEY_CURRENT_USER,path,L"Jarvis LG Control",RRF_RT_REG_SZ,nullptr,command,&bytes)) return;
    if(!GetModuleFileNameW(nullptr,file,32768)) return;
    std::wstring old(file);
    old=old.substr(0,old.find_last_of(L'\\')+1)+L"JarvisLGControl.exe";
    if(std::wstring(command)==L"\""+old+L"\" --background" && change(true))
        RegDeleteKeyValueW(HKEY_CURRENT_USER,path,L"Jarvis LG Control");
}
}
