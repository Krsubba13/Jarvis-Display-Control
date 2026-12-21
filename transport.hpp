#pragma once
#include "receive.hpp"
#include <memory>
#include <stdexcept>
#pragma comment(lib, "winhttp.lib")

namespace webos {
// Порядок полей гарантирует закрытие сокета до соединения и сессии.
// Для повторной регистрации создаём полностью новое соединение.
class Transport {
    using Handle = std::unique_ptr<void, decltype(&WinHttpCloseHandle)>;
    Handle session{nullptr, WinHttpCloseHandle};
    Handle connection{nullptr, WinHttpCloseHandle};
    Handle socket{nullptr, WinHttpCloseHandle};
public:
    explicit Transport(const wchar_t* host, bool secure = false, const wchar_t* resource = L"/") {
        session.reset(WinHttpOpen(L"JarvisDev/0.1", WINHTTP_ACCESS_TYPE_NO_PROXY, nullptr, nullptr, 0));
        if (!session || !WinHttpSetTimeouts(session.get(), 3000, 3000, 3000, 15000))
            throw std::runtime_error("session");
        connection.reset(WinHttpConnect(session.get(), host, secure ? 3001 : 3000, 0));
        if (!connection) throw std::runtime_error("connect");
        Handle request(WinHttpOpenRequest(connection.get(), L"GET", resource, nullptr,
            nullptr, nullptr, secure ? WINHTTP_FLAG_SECURE : 0), WinHttpCloseHandle);
        // Не пересылаем данные сопряжения на адрес из HTTP-перенаправления.
        DWORD policy = WINHTTP_OPTION_REDIRECT_POLICY_NEVER;
        if (!request || !WinHttpSetOption(request.get(), WINHTTP_OPTION_REDIRECT_POLICY, &policy, sizeof(policy))
            || !WinHttpSetOption(request.get(), WINHTTP_OPTION_UPGRADE_TO_WEB_SOCKET, nullptr, 0)
            || !WinHttpSendRequest(request.get(), nullptr, 0, nullptr, 0, 0, 0)
            || !WinHttpReceiveResponse(request.get(), nullptr))
            throw std::runtime_error("upgrade");
        socket.reset(WinHttpWebSocketCompleteUpgrade(request.get(), 0));
        if (!socket) throw std::runtime_error("socket");
    }

    void send(std::string message) {
        if (WinHttpWebSocketSend(socket.get(), WINHTTP_WEB_SOCKET_UTF8_MESSAGE_BUFFER_TYPE,
            message.data(), static_cast<DWORD>(message.size()))) throw std::runtime_error("send");
    }

    std::string receive() {
        std::string message;
        if (receiveText(socket.get(), message)) throw std::runtime_error("receive");
        return message;
    }
};
}



