#pragma once
#include "key_store.hpp"
#include <winrt/Windows.Data.Json.h>
#include <iostream>
#pragma comment(lib, "windowsapp.lib")

namespace webos {
using winrt::Windows::Data::Json::JsonObject;
using winrt::Windows::Data::Json::JsonValue;

// Для переключения HDMI на SM9000 требуется LAUNCH. CONTROL_MOUSE_AND_KEYBOARD
// открывает штатный пульт, WRITE_SETTINGS запрашивает запись параметров без
// гарантии выдачи права. Сериализатор
// экранирует ключ как строковое значение, не меняя структуру манифеста.
inline std::string registrationRequest(const std::string& key) {
    auto request = JsonObject::Parse(LR"({"id":"register-1","type":"register","payload":{"pairingType":"PROMPT","manifest":{"manifestVersion":1,"appVersion":"0.1","permissions":["CONTROL_AUDIO","CONTROL_POWER","CONTROL_INPUT_TV","READ_INPUT_DEVICE_LIST","READ_RUNNING_APPS","READ_POWER_STATE","READ_SETTINGS","CONTROL_DISPLAY","LAUNCH","READ_UPDATE_INFO","WRITE_SETTINGS","CONTROL_MOUSE_AND_KEYBOARD"]}}})");
    if (!key.empty()) request.GetNamedObject(L"payload").SetNamedValue(
        L"client-key", JsonValue::CreateStringValue(winrt::to_hstring(key)));
    return winrt::to_string(request.Stringify());
}

enum class Registration { accepted, invalidKey, rejected };

// Телевизор может сам показать запрос подтверждения при устаревшем ключе.
// В таком случае ждём итоговый ответ и не дублируем запрос на экране.
template<class Channel>
Registration registerDevice(Channel& channel, const KeyStore& store, const std::string& key) {
    channel.send(registrationRequest(key));
    bool prompted = false;
    for (int count = 0; count < 8; ++count) {
        auto reply = JsonObject::Parse(winrt::to_hstring(channel.receive()));
        if (reply.GetNamedString(L"id", L"") != L"register-1") continue;
        auto type = reply.GetNamedString(L"type");
        if (type == L"response") {
            prompted = true;
            std::cout << "Confirm pairing on the TV if prompted." << std::endl;
        } else if (type == L"registered") {
            auto issued = winrt::to_string(reply.GetNamedObject(L"payload").GetNamedString(L"client-key", L""));
            if (issued.empty() && (key.empty() || prompted)) throw std::runtime_error("missing key");
            if (!issued.empty() && issued != key) store.save(issued);
            std::cout << ((!prompted && !key.empty()) ? "Saved registration accepted.\n" : "Pairing confirmed.\n");
            return Registration::accepted;
        } else if (type == L"error") {
            // Отказ пользователя и сетевые сбои не должны запускать цикл
            // сопряжения. Повторяем только явную ошибку авторизации.
            auto error = reply.GetNamedString(L"error", L"");
            std::wstring_view reason(error);
            if (!prompted && !key.empty() && (reason.starts_with(L"401 ") ||
                reason.starts_with(L"403 ") || reason.find(L"invalid client-key") != reason.npos))
                return Registration::invalidKey;
            return Registration::rejected;
        }
    }
    throw std::runtime_error("response limit");
}

template<class Factory>
auto authorizeWith(Factory open, const KeyStore& store, bool forcePair) {
    auto key = forcePair ? std::string{} : store.load();
    for (;;) {
        auto channel = open();
        auto result = registerDevice(channel, store, key);
        if (result == Registration::accepted) return channel;
        if (result != Registration::invalidKey || key.empty()) throw std::runtime_error("rejected");
        // После явного отказа разрешена ровно одна попытка без ключа.
        key.clear();
    }
}

template<class Channel>
Channel authorize(const wchar_t* host, const KeyStore& store, bool forcePair) {
    return authorizeWith([&]{ return Channel(host); }, store, forcePair);
}
}
