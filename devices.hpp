#pragma once
#include "discovery.hpp"
#include <sstream>

namespace webos {
// Последний адрес служит подсказкой для быстрого старта. Только совпадение
// UUID разрешает использование сохранённого для телевизора ключа.
inline Device selected(const std::filesystem::path& root=storageDirectory()) {
    Device device{};
    std::ifstream input(root / "selected.txt");
    std::string id, ip;
    if (input >> id >> ip >> device.secure) {
        device.uuid = winrt::to_hstring(id);
        device.ip = winrt::to_hstring(ip);
        if (validId(device.uuid) && localAddress(device.ip)) return device;
    }
    return {};
}

// Удаляем только файлы известного UUID. Старый адрес мог перейти другому
// устройству, поэтому его запись удаляем лишь при совпадении ключей DPAPI.
// Флаг запрета понижения WSS сохраняем и после удаления сопряжения.
inline void eraseProfile(const std::filesystem::path& root,const Text& id){
    if(!validId(id))throw std::runtime_error("uuid");
    auto saved=selected(root);
    auto key=root/(id+L".dpapi");
    if(saved.uuid==id){
        auto old=root/(saved.ip+L".dpapi");
        if(std::filesystem::exists(old)){
            bool same=false;
            try{
                auto a=KeyStore(key).load();
                auto b=KeyStore(old).load();
                same=!a.empty() && a==b;
                SecureZeroMemory(a.data(),a.size());
                SecureZeroMemory(b.data(),b.size());
            }catch(...){}
            if(same)std::filesystem::remove(old);
        }
        // После явного сброса нельзя подставить ключ из старого профиля
        // по IP при следующем запуске. Маркер не содержит данных устройства.
        std::ofstream marker(root/L"migration.done");
        if(!(marker<<"1"))throw std::runtime_error("migration");
    }
    for(auto suffix:{L".mac",L".readonly",L".dpapi"})std::filesystem::remove(root/(id+suffix));
    if(saved.uuid==id)std::filesystem::remove(root/L"selected.txt");
}

inline void remember(const Device& device) {
    auto root = storageDirectory();
    std::filesystem::create_directories(root);
    // Признак успешного WSS сохраняем отдельно для каждого UUID.
    if (device.secure) {
        std::ofstream pin(root / (device.uuid + L".wss"));
        if (!(pin << "1")) throw std::runtime_error("wss");
    }
    auto temp = root / (std::to_wstring(GetCurrentProcessId()) + L".selection");
    std::ofstream output(temp, std::ios::trunc);
    output << winrt::to_string(device.uuid) << ' ' << winrt::to_string(device.ip) << ' ' << device.secure;
    output.close();
    if (!output || !MoveFileExW(temp.c_str(), (root / "selected.txt").c_str(),
        MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) throw std::runtime_error("selection");
}

inline Device locate(const Device& saved) {
    if (!saved.uuid.empty()) {
        try {
            auto current = inspect(saved.ip, saved.secure);
            if (current.uuid == saved.uuid) {
                current.name = saved.name;
                current.model = saved.model;
                return current;
            }
        } catch (...) {}
    }
    for (auto& found : discover())
        if (found.uuid == saved.uuid && (!saved.secure || found.secure)) return found;
    throw std::runtime_error("offline");
}

inline Transport connectDevice(const Device& device, bool repair = false) {
    if (!validId(device.uuid) || !localAddress(device.ip)) throw std::runtime_error("device");
    auto previous = selected();
    if (!device.secure && ((previous.uuid == device.uuid && previous.secure)
        || std::filesystem::exists(storageDirectory() / (device.uuid + L".wss"))))
        throw std::runtime_error("downgrade");
    auto root = storageDirectory();
    auto file = root / (device.uuid + L".dpapi");
    auto legacy = root / (device.ip + L".dpapi");
    // Перенос старого файла выполняется только при первом выборе. После
    // успешной регистрации создаём независимую запись с именем UUID.
    bool migrate = !repair && previous.uuid.empty() && !std::filesystem::exists(root/L"migration.done") && !std::filesystem::exists(file)
        && std::filesystem::exists(legacy);
    KeyStore store(migrate ? legacy : file);
    auto channel = authorizeWith([&]{
        Transport socket(device.ip.c_str(), device.secure);
        if (identify(socket) != device.uuid) throw std::runtime_error("identity");
        return socket;
    }, store, repair);
    if (migrate) KeyStore(file).save(store.load());
    remember(device);
    return channel;
}
}

