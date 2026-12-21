#include "state.hpp"
using namespace webos;

// Печатаем только заранее выбранные поля и числовой код ошибки.
// Путь виртуального пульта содержит временный токен и не выводится.
void result(Client& client, const Text& name) {
    constexpr const char* labels[]{"OK","permission","missing","parameter","rejected"};
    std::cout << winrt::to_string(name) << " " << labels[int(client.failure.kind)] << " " << client.failure.code << std::endl;
}
// Для живого теста меняем один параметр на один шаг. Обязательно
// перечитываем состояние, даже если API отказал в приёме команды.
// При потере связи восстанавливаем значение через новое соединение.
bool testPicture(const Device& device, Client& client, Text key, int initial) {
    auto writeValue = [&](Client& connection, int value) {
        JsonObject args, values;
        values.SetNamedValue(key,JsonValue::CreateNumberValue(value));
        args.SetNamedValue(L"settings",values);
        args.SetNamedValue(L"category",JsonValue::CreateStringValue(L"picture"));
        connection.request(L"settings/setSystemSettings",args);
    };
    auto readValue = [&](Client& connection) {
        Sleep(650);
        auto state = readState(connection);
        return (key == L"brightness" ? state.brightness : state.backlight).value_or(-1);
    };
    int target = initial > 0 ? initial - 1 : initial + 1;
    try {
        writeValue(client,target);
        result(client,key);
        int actual = readValue(client);
        std::cout << "Requested=" << target << " actual=" << actual << " original=" << initial << std::endl;
        if (actual == initial) return true;
    } catch (...) {}
    for (int i=0;i<3;i++) try {
        Client recovery(device);
        writeValue(recovery,initial);
        if (readValue(recovery) == initial) {
            std::cout << "Original value restored\n";
            return true;
        }
    } catch (...) {}
    return false;
}

int main(int argc, char** argv) try {
    SetConsoleOutputCP(CP_UTF8);
    winrt::init_apartment();
    Network network;
    auto device = locate(selected());
    Text version;
    Transport socket(device.ip.c_str(), device.secure);
    if (identify(socket,&version) != device.uuid) return 1;
    std::cout << winrt::to_string(version) << std::endl;
    Client client(device);
    for (auto path : {L"system/getSystemInfo", L"com.webos.service.update/getCurrentSWInformation",
        L"com.webos.service.networkinput/getPointerInputSocket", L"tv/getExternalInputList"}) {
        auto data = client.request(path);
        result(client,path);
        if (!data) continue;
        for (auto field : {L"modelName",L"model_name",L"major_ver",L"minor_ver",L"product_name"})
            if (data.HasKey(field)) std::cout << winrt::to_string(field) << "=" << winrt::to_string(data.GetNamedValue(field).Stringify()) << std::endl;
        if (data.HasKey(L"devices")) {
            auto list = data.GetNamedArray(L"devices");
            for (unsigned i=0;i<list.Size();i++) {
                auto p=list.GetObjectAt(i);
                for (auto k : {L"id",L"appId",L"connected",L"activate",L"active",L"label"})
                    if (p.HasKey(k)) std::cout << winrt::to_string(k) << "=" << winrt::to_string(p.GetNamedValue(k).Stringify()) << " ";
                std::cout << std::endl;
            }
        }
    }
    auto state = readState(client);
    std::cout << "active=" << winrt::to_string(state.activeInput) << std::endl;
    bool test = argc == 2 && std::string_view(argv[1]) == "--same";
    if (test && !state.activeInput.empty()) {
        execute(client,state,Action::input,0,state.activeInput);
        result(client,L"switchInput");
    }
    for (auto key : {L"brightness",L"backlight",L"oledLight",L"oledPixelBrightness"}) {
        Text query = Text(LR"({"category":"picture","keys":[")") + key + LR"("]})";
        auto data = client.request(L"settings/getSystemSettings",JsonObject::Parse(query));
        result(client,key);
        if (!data || !data.HasKey(L"settings")) continue;
        auto settings = data.GetNamedObject(L"settings");
        auto value = percent(settings,key);
        if (!value) continue;
        std::cout << "value=" << *value << std::endl;
        if (argc == 2 && std::string_view(argv[1]) == "--picture" &&
            (Text(key) == L"brightness" || Text(key) == L"backlight") &&
            !testPicture(device,client,key,*value)) return 3;
        if (!test) continue;
        for (bool numeric : {false,true}) {
            JsonObject args, values;
            args.SetNamedValue(L"category",JsonValue::CreateStringValue(L"picture"));
            values.SetNamedValue(key,numeric ? JsonValue::CreateNumberValue(*value) :
                JsonValue::CreateStringValue(std::to_wstring(*value)));
            args.SetNamedValue(L"settings",values);
            client.request(L"settings/setSystemSettings",args);
            if (Text(key) == L"brightness" && numeric && client.failure.kind == Fault::permission)
                recordBrightnessRefusal(device,client.failure.code);
            result(client,numeric ? L"set number" : L"set string");
        }
    }
    return 0;
} catch (...) { std::cerr << "Diagnostics failed\n"; return 1; }
