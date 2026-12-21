#pragma once
#include "devices.hpp"

namespace webos {
// При подключении запоминаем адрес сетевого адаптера только для соседнего
// узла. MAC маршрутизатора нельзя использовать для пробуждения телевизора.
inline std::string captureMac(const Device& device) {
    IN_ADDR destination{};
    if (!InetPtonW(AF_INET, device.ip.c_str(), &destination)) return {};
    MIB_IPFORWARDROW route{};
    if (GetBestRoute(destination.S_un.S_addr, 0, &route) || route.dwForwardType != MIB_IPROUTE_TYPE_DIRECT) return {};
    ULONG bytes[2]{}, size = 6;
    if (SendARP(destination.S_un.S_addr, 0, bytes, &size) || size != 6) return {};
    std::string mac(reinterpret_cast<char*>(bytes), size);
    if ((mac[0] & 1) || mac == std::string(6, 0)) return {};
    KeyStore(storageDirectory() / (device.uuid + L".mac")).save(mac);
    return mac;
}

// Отправка Magic Packet подтверждает только передачу датаграммы. Признаком
// включения будет новое авторизованное соединение с тем же UUID.
inline bool wake(const std::string& mac) {
    if (mac.size() != 6) return false;
    std::string packet(6, '\xff');
    for (int i = 0; i < 16; ++i) packet += mac;
    Datagram udp;
    BOOL enable = TRUE;
    if (setsockopt(udp.value, SOL_SOCKET, SO_BROADCAST, reinterpret_cast<char*>(&enable), sizeof(enable))) return false;
    sockaddr_in target{};
    target.sin_family = AF_INET;
    target.sin_port = htons(9);
    target.sin_addr.s_addr = INADDR_BROADCAST;
    return sendto(udp.value, packet.data(), static_cast<int>(packet.size()), 0,
        reinterpret_cast<sockaddr*>(&target), sizeof(target)) == static_cast<int>(packet.size());
}
}

