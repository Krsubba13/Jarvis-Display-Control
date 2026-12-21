#pragma once
#include "devices.hpp"
#include <optional>
#include <winrt/Windows.Foundation.Collections.h>

namespace webos {
// Последовательный обмен SSAP. Для неподдерживаемой команды возвращаем
// пустой объект WinRT. Ошибка транспорта передаётся механизму восстановления.
// Код и категория отказа отделены от ответа. В интерфейс и тесты не
// передаём произвольные сообщения телевизора, адреса сокетов и ключи.
enum class Fault { none, permission, missing, parameter, rejected };
struct Failure {
    Fault kind = Fault::none;
    int code = 0;
};
inline Failure classifyCode(int code) {
    if (code == 401 || code == 403) return {Fault::permission,code};
    if (code == 404) return {Fault::missing,code};
    if (code == 400) return {Fault::parameter,code};
    return {Fault::rejected,code};
}
inline Failure classify(JsonObject reply) {
    Text reason(reply.GetNamedString(L"error", L""));
    auto data = reply.GetNamedObject(L"payload", nullptr);
    int code = data ? int(data.GetNamedNumber(L"errorCode", 0)) : 0;
    if (reason.size() >= 3 && reason.substr(0,3).find_first_not_of(L"0123456789") == Text::npos)
        code = std::stoi(reason.substr(0,3));
    if (data) reason += data.GetNamedString(L"errorText", L"");
    std::transform(reason.begin(),reason.end(),reason.begin(),towlower);

    if (code == 401 || code == 403 || reason.find(L"denied") != Text::npos || reason.find(L"permission") != Text::npos)
        return {Fault::permission, code};
    if (code == 404 || reason.find(L"not found") != Text::npos || reason.find(L"no such") != Text::npos || reason.find(L"unknown method") != Text::npos)
        return {Fault::missing, code};
    if (code == 400 || reason.find(L"parameter") != Text::npos) return {Fault::parameter, code};
    return {Fault::rejected, code};
}
// Передаём интерфейсу только локальную расшифровку кода.
inline Text explanation(Failure failure) {
    Text reason;
    switch (failure.kind) {
    case Fault::permission: reason = L"Нет разрешения LG"; break;
    case Fault::missing: reason = L"Метод не поддерживается"; break;
    case Fault::parameter: reason = L"Неверный параметр"; break;
    default: reason = L"Нет подтверждения от LG"; break;
    }
    if (failure.code) reason += L" (" + std::to_wstring(failure.code) + L")";
    return reason;
}

class Client {
    Transport channel;
    unsigned long serial = 0;
public:
    Failure failure{};
    explicit Client(Transport socket) : channel(std::move(socket)) {}
    explicit Client(const Device& device) : channel(connectDevice(device)) {}
    JsonObject request(const Text& path, JsonObject payload = nullptr) {
        failure = {};
        Text id = L"cmd-" + std::to_wstring(++serial);
        JsonObject query;
        query.SetNamedValue(L"id", JsonValue::CreateStringValue(id));
        query.SetNamedValue(L"type", JsonValue::CreateStringValue(L"request"));
        query.SetNamedValue(L"uri", JsonValue::CreateStringValue(L"ssap://" + path));
        if (payload) query.SetNamedValue(L"payload", payload);
        channel.send(winrt::to_string(query.Stringify()));
        for (int i = 0; i < 8; ++i) {
            auto reply = JsonObject::Parse(winrt::to_hstring(channel.receive()));
            if (reply.GetNamedString(L"id", L"") != id) continue;
            if (reply.GetNamedString(L"type") != L"response") { failure = classify(reply); return nullptr; }
            auto data = reply.GetNamedObject(L"payload");
            if (!data.GetNamedBoolean(L"returnValue", true)) { failure = classify(reply); return nullptr; }
            return data;
        }
        throw std::runtime_error("protocol");
    }
};
}
