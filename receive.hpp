#pragma once
#include <windows.h>
#include <winhttp.h>
#include <string>
#include <array>
namespace webos {
// Принимаем полный текстовый ответ, включая фрагменты.
inline DWORD receiveText(HINTERNET socket, std::string& message) {
    message.clear();
    std::array<char, 4096> buffer{};
    for (;;) {
        DWORD count = 0;
        WINHTTP_WEB_SOCKET_BUFFER_TYPE type{};
        const DWORD error = WinHttpWebSocketReceive(socket, buffer.data(),
            static_cast<DWORD>(buffer.size()), &count, &type);
        if (error != ERROR_SUCCESS) return error;
        if (type == WINHTTP_WEB_SOCKET_CLOSE_BUFFER_TYPE) return ERROR_CONNECTION_ABORTED;
        if (type != WINHTTP_WEB_SOCKET_UTF8_FRAGMENT_BUFFER_TYPE &&
            type != WINHTTP_WEB_SOCKET_UTF8_MESSAGE_BUFFER_TYPE) return ERROR_INVALID_DATA;
        // Ограничение размера ответа для защиты памяти.
        if (message.size() + count > 1024 * 1024) return ERROR_BUFFER_OVERFLOW;
        message.append(buffer.data(), count);
        if (type == WINHTTP_WEB_SOCKET_UTF8_MESSAGE_BUFFER_TYPE) return ERROR_SUCCESS;
    }
}
}
