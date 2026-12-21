#pragma once
#include "control.hpp"

namespace webos {
// Снимок содержит только прочитанные значения. Отсутствие значения означает,
// что телевизор не сообщил параметр, и панель должна отключить регулятор.
// Подключение устройства к разъёму и текущий выбор входа независимы.
struct Input { Text id, application, label; std::optional<bool> connected; };
struct State {
    std::optional<int> volume, brightness, backlight;
    Failure pictureError, inputError;
    std::optional<bool> muted;
    Text power, activeInput;
    std::vector<Input> inputs;
};
// Старую отметку без кода не используем как доказательство отказа.
// Повторная проверка доступна также вручную из панели изображения.
inline int brightnessRestriction(const Device& device) {
    auto path = storageDirectory() / (device.uuid + L".readonly");
    std::error_code error;
    auto time = std::filesystem::last_write_time(path, error);
    if (error || decltype(time)::clock::now() - time >= std::chrono::hours(24)) return 0;
    int code = 0;
    std::ifstream(path) >> code;
    return code;
}
inline bool brightnessReadOnly(const Device& device) { return brightnessRestriction(device) != 0; }
inline void recordBrightnessRefusal(const Device& device, int code) {
    std::ofstream(storageDirectory() / (device.uuid + L".readonly")) << code;
}

enum class Action { volume, mute, brightness, input, off };

inline std::optional<int> percent(JsonObject object, const wchar_t* name) {
    if (!object || !object.HasKey(name)) return {};
    auto value = object.GetNamedValue(name);
    using winrt::Windows::Data::Json::JsonValueType;
    if (value.ValueType() == JsonValueType::String) {
        Text number(value.GetString());
        if (number.empty() || number.size() > 3 || number.find_first_not_of(L"0123456789") != Text::npos) return {};
        int n = std::stoi(number);
        if (n <= 100) return n;
    } else if (value.ValueType() == JsonValueType::Number) {
        double n = value.GetNumber();
        if (n >= 0 && n <= 100) return static_cast<int>(n);
    }
    return {};
}

// Получаем фактические параметры, включая изменения от пульта. Проверка
// чтения выполняется независимо для каждой группы функций разных прошивок.
inline State readState(Client& client) {
    State state;
    if (auto audio = client.request(L"audio/getVolume")) {
        state.volume = percent(audio, L"volume");
        if (audio.HasKey(L"muted")) state.muted = audio.GetNamedBoolean(L"muted");
        else if (audio.HasKey(L"mute")) state.muted = audio.GetNamedBoolean(L"mute");
    }
    auto picture = client.request(L"settings/getSystemSettings",
        JsonObject::Parse(LR"({"category":"picture","keys":["brightness"]})"));
    if (picture && picture.HasKey(L"settings"))
        state.brightness = percent(picture.GetNamedObject(L"settings"), L"brightness");
    state.pictureError = client.failure;
    // Подсветка ЖК-панели и уровень чёрного — независимые величины.
    auto light = client.request(L"settings/getSystemSettings",
        JsonObject::Parse(LR"({"category":"picture","keys":["backlight"]})"));
    if (light && light.HasKey(L"settings"))
        state.backlight = percent(light.GetNamedObject(L"settings"), L"backlight");
    if (auto power = client.request(L"com.webos.service.tvpower/power/getPowerState"))
        state.power = power.GetNamedString(L"state", L"");
    if (auto ports = client.request(L"tv/getExternalInputList"); ports && ports.HasKey(L"devices")) {
        auto list = ports.GetNamedArray(L"devices");
        for (unsigned i = 0; i < list.Size(); ++i) {
            auto item = list.GetObjectAt(i);
            Text id(item.GetNamedString(L"id", L""));
            if (!id.starts_with(L"HDMI")) continue;
            Input port{id, Text(item.GetNamedString(L"appId", L"")), Text(item.GetNamedString(L"label", L"")), {}};
            if (item.HasKey(L"connected") && item.GetNamedValue(L"connected").ValueType() ==
                winrt::Windows::Data::Json::JsonValueType::Boolean) port.connected = item.GetNamedBoolean(L"connected");
            state.inputs.push_back(std::move(port));
        }
        if (auto app = client.request(L"com.webos.applicationManager/getForegroundAppInfo")) {
            auto current = app.GetNamedString(L"appId", L"");
            for (auto& port : state.inputs)
                if (!port.application.empty() && port.application == current) state.activeInput = port.id;
        }
        state.inputError = client.failure;
    } else state.inputError = client.failure;
    return state;
}

// Явный отказ API не считается успехом. Для яркости используем только
// публичный SSAP, без обращения к привилегированным службам телевизора.
inline bool execute(Client& client, const State& state, Action action, int value = 0, Text input = {}) {
    client.failure = {};
    JsonObject args;
    switch (action) {
    case Action::volume:
        if (!state.volume || value < 0 || value > 100) return false;
        args.SetNamedValue(L"volume", JsonValue::CreateNumberValue(value));
        return !!client.request(L"audio/setVolume", args);
    case Action::mute:
        if (!state.muted) return false;
        args.SetNamedValue(L"mute", JsonValue::CreateBooleanValue(value != 0));
        return !!client.request(L"audio/setMute", args);
    case Action::brightness: {
        if (!state.brightness || value < 0 || value > 100) return false;
        JsonObject settings;
        settings.SetNamedValue(L"brightness", JsonValue::CreateNumberValue(value));
        args.SetNamedValue(L"category", JsonValue::CreateStringValue(L"picture"));
        args.SetNamedValue(L"settings", settings);
        return !!client.request(L"settings/setSystemSettings", args);
    }
    case Action::input:
        for (auto& port : state.inputs) if (port.id == input) {
            args.SetNamedValue(L"inputId", JsonValue::CreateStringValue(input));
            return !!client.request(L"tv/switchInput", args);
        }
        return false;
    case Action::off:
        return !state.power.empty() && !!client.request(L"system/turnOff");
    }
    return false;
}
}
