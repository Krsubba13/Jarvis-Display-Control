#pragma once
#include "control.hpp"

namespace webos {
// Дополнительный WebSocket пульта выдаётся телевизором после регистрации.
// Не разрешаем адрес другого узла, понижение WSS, фрагменты и заголовки.
// Временный путь остаётся только в памяти на время подключения.
inline Text remoteResource(const Device& device, const Text& url) {
    Text origin = (device.secure ? L"wss://" : L"ws://") + device.ip +
        (device.secure ? L":3001" : L":3000");
    if (url.size() > 2048 || !url.starts_with(origin + L"/resources/") ||
        url.find_first_of(L"\r\n\\# ") != Text::npos || url.find(L"..") != Text::npos)
        throw std::runtime_error("remote address");
    return url.substr(origin.size());
}

inline std::unique_ptr<Transport> openRemote(Client& client, const Device& device) {
    auto info = client.request(L"com.webos.service.networkinput/getPointerInputSocket");
    if (!info) return {};
    auto path = remoteResource(device, Text(info.GetNamedString(L"socketPath")));
    return std::make_unique<Transport>(device.ip.c_str(), device.secure, path.c_str());
}

// Одна команда соответствует одному нажатию пользователя. Без обратной
// связи о фокусе меню недопустима автоматическая серия нажатий.
inline void sendButton(Transport& channel, const Text& key) {
    for (auto allowed : {L"MENU",L"BACK",L"UP",L"DOWN",L"LEFT",L"RIGHT",L"ENTER"}) {
        if (key == allowed) {
            channel.send("type:button\nname:" + winrt::to_string(key) + "\n\n");
            return;
        }
    }
    throw std::runtime_error("remote key");
}
}
