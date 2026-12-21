#pragma once
#include <winsock2.h>
#include <ws2tcpip.h>
#include <iphlpapi.h>
#include "transport.hpp"
#include "authorization.hpp"
#include <winrt/Windows.Data.Xml.Dom.h>
#include <map>
#include <algorithm>
#pragma comment(lib, "ws2_32.lib")
#pragma comment(lib, "iphlpapi.lib")

namespace webos {
using Text = std::wstring;
struct Device {
    Text ip, uuid, name, model;
    bool secure = false;
    Text label() const { return (name.empty() ? L"LG webOS" : name) + L"  " + model + L"  ·  " + ip; }
};

// Winsock используется как для поиска, так и для отправки Wake-on-LAN.
struct Network {
    Network() { WSADATA data{}; if (WSAStartup(MAKEWORD(2,2), &data)) throw std::runtime_error("winsock"); }
    ~Network() { WSACleanup(); }
};
struct Datagram {
    SOCKET value = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
    ~Datagram() { if (value != INVALID_SOCKET) closesocket(value); }
};

inline bool localAddress(const Text& ip) {
    IN_ADDR address{};
    if (InetPtonW(AF_INET, ip.c_str(), &address) != 1) return false;
    auto n = ntohl(address.S_un.S_addr);
    return n >> 24 == 10 || n >> 20 == 0xac1 || n >> 16 == 0xc0a8 || n >> 16 == 0xa9fe;
}

// При наличии VPN маршрут по умолчанию может не вести к телевизору.
// Выбираем интерфейсы с IPv4 и поддержкой многоадресной передачи.
inline std::vector<IN_ADDR> interfaces() {
    ULONG size = 16384;
    std::vector<BYTE> buffer(size);
    for (;;) {
        auto first = reinterpret_cast<IP_ADAPTER_ADDRESSES*>(buffer.data());
        auto result = GetAdaptersAddresses(AF_INET, 0, nullptr, first, &size);
        if (result == ERROR_BUFFER_OVERFLOW) { buffer.resize(size); continue; }
        std::vector<IN_ADDR> list;
        if (result != NO_ERROR) return list;
        for (auto a = first; a; a = a->Next) {
            if (a->OperStatus != IfOperStatusUp || (a->Flags & IP_ADAPTER_NO_MULTICAST)
                || a->IfType == IF_TYPE_SOFTWARE_LOOPBACK) continue;
            for (auto u = a->FirstUnicastAddress; u; u = u->Next)
                list.push_back(reinterpret_cast<sockaddr_in*>(u->Address.lpSockaddr)->sin_addr);
        }
        return list;
    }
}

// Принимаем только канонический UUID. Значение далее используется как имя файла.
inline bool validId(const Text& id) {
    if (id.size() != 36) return false;
    for (size_t i = 0; i < id.size(); ++i) {
        if (i == 8 || i == 13 || i == 18 || i == 23) { if (id[i] != '-') return false; }
        else if (!iswxdigit(id[i])) return false;
    }
    return true;
}

// HELLO не содержит ключа. Проверяем UUID непосредственно в том сокете,
// которому затем доверим регистрацию, включая повторное подключение по DHCP.
inline Text identify(Transport& channel, Text* version = nullptr) {
    channel.send(R"({"id":"hello","type":"hello","payload":{}})");
    auto reply = JsonObject::Parse(winrt::to_hstring(channel.receive()));
    if (reply.GetNamedString(L"type") != L"hello") throw std::runtime_error("hello");
    auto payload = reply.GetNamedObject(L"payload");
    if (version) *version = Text(payload.GetNamedString(L"deviceOS", L"")) + L" " +
        Text(payload.GetNamedString(L"deviceOSVersion", L"")) + L" " +
        Text(payload.GetNamedString(L"deviceOSReleaseVersion", L""));
    Text id(payload.GetNamedString(L"deviceUUID"));
    if (!validId(id)) throw std::runtime_error("uuid");
    std::transform(id.begin(), id.end(), id.begin(), towlower);
    return id;
}

inline Device inspect(const Text& ip, bool requireSecure = false) {
    if (!localAddress(ip)) throw std::runtime_error("local IPv4");
    Device device{};
    device.ip = ip;
    // Штатная проверка цепочки и имени сертификата WinHTTP остаётся включённой.
    // После успешного WSS выбранное устройство больше не переводим на WS.
    try {
        Transport channel(ip.c_str(), true);
        device.uuid = identify(channel);
        device.secure = true;
    } catch (...) {
        if (requireSecure) throw;
        Transport channel(ip.c_str());
        device.uuid = identify(channel);
    }
    return device;
}

// LOCATION из UDP недоверен. Запрашиваем только корневое описание по адресу
// отправителя и объявленному порту, без перенаправлений и внешних сущностей.
inline void describe(Device& device, unsigned short port) {
    using Handle = std::unique_ptr<void, decltype(&WinHttpCloseHandle)>;
    Handle session(WinHttpOpen(L"JarvisDev", WINHTTP_ACCESS_TYPE_NO_PROXY, nullptr, nullptr, 0), WinHttpCloseHandle);
    if (!session) return;
    WinHttpSetTimeouts(session.get(), 1500, 1500, 1500, 1500);
    Handle connection(WinHttpConnect(session.get(), device.ip.c_str(), port, 0), WinHttpCloseHandle);
    if (!connection) return;
    Handle request(WinHttpOpenRequest(connection.get(), L"GET", L"/", nullptr, nullptr, nullptr, 0), WinHttpCloseHandle);
    DWORD policy = WINHTTP_OPTION_REDIRECT_POLICY_NEVER;
    if (!request || !WinHttpSetOption(request.get(), WINHTTP_OPTION_REDIRECT_POLICY, &policy, sizeof(policy))
        || !WinHttpSendRequest(request.get(), nullptr, 0, nullptr, 0, 0, 0)
        || !WinHttpReceiveResponse(request.get(), nullptr)) return;
    std::string xml;
    char block[4096];
    DWORD read = 0;
    do {
        if (!WinHttpReadData(request.get(), block, sizeof(block), &read)) return;
        xml.append(block, read);
        if (xml.size() > 131072) return;
    } while (read);
    using namespace winrt::Windows::Data::Xml::Dom;
    XmlLoadSettings settings;
    settings.ProhibitDtd(true);
    settings.ResolveExternals(false);
    XmlDocument document;
    document.LoadXml(winrt::to_hstring(xml), settings);
    auto field = [&](const wchar_t* name) -> Text {
        auto nodes = document.GetElementsByTagName(name);
        // Удаляем управляющие символы из сетевых имён до вывода в консоль и панель.
        auto value = nodes.Length() ? Text(nodes.Item(0).InnerText()).substr(0, 100) : Text{};
        std::erase_if(value, [](wchar_t c) { return c < 32 || (c >= 127 && c <= 159); });
        return value;
    };
    device.name = field(L"friendlyName");
    device.model = field(L"modelName");
}

inline std::string header(const std::string& data, const std::string& field) {
    auto start = data.find("\r\n" + field + ":");
    if (start == data.npos) return {};
    start = data.find_first_not_of(" \t", start + field.size() + 3);
    if (start == data.npos) return {};
    return data.substr(start, data.find("\r\n", start) - start);
}

// Для webOS служба DIAL часто сообщает точную модель, а Second Screen
// только общее название. Объединяем объявления по адресу до проверки HELLO.
inline std::vector<Device> discover() {
    Datagram udp;
    sockaddr_in target{};
    target.sin_family = AF_INET;
    target.sin_port = htons(1900);
    InetPtonA(AF_INET, "239.255.255.250", &target.sin_addr);
    constexpr char service[] = "urn:lge-com:service:webos-second-screen:1";
    constexpr char dial[] = "urn:dial-multiscreen-org:service:dial:1";
    for (auto address : interfaces()) {
        if (setsockopt(udp.value, IPPROTO_IP, IP_MULTICAST_IF,
            reinterpret_cast<const char*>(&address), sizeof(address))) continue;
        for (auto type : {service, dial, "urn:lge:device:tv:1"}) {
            auto query = std::string("M-SEARCH * HTTP/1.1\r\nHOST: 239.255.255.250:1900\r\n"
                "MAN: \"ssdp:discover\"\r\nMX: 1\r\nST: ") + type + "\r\n\r\n";
            sendto(udp.value, query.data(), static_cast<int>(query.size()), 0,
                reinterpret_cast<sockaddr*>(&target), sizeof(target));
        }
    }
    struct Ports { bool lg = false; unsigned short primary = 0, detail = 0; };
    std::map<Text, Ports> hosts;
    DWORD wait = 200;
    setsockopt(udp.value, SOL_SOCKET, SO_RCVTIMEO, reinterpret_cast<char*>(&wait), sizeof(wait));
    auto end = GetTickCount64() + 2000;
    while (GetTickCount64() < end && hosts.size() < 64) {
        char packet[8192], ip[INET_ADDRSTRLEN];
        sockaddr_in from{};
        int length = sizeof(from);
        int n = recvfrom(udp.value, packet, sizeof(packet), 0, reinterpret_cast<sockaddr*>(&from), &length);
        if (n <= 0 || !InetNtopA(AF_INET, &from.sin_addr, ip, sizeof(ip))) continue;
        std::string data(packet, n);
        std::transform(data.begin(), data.end(), data.begin(), [](unsigned char ch){return char(tolower(ch));});
        auto type = header(data, "st");
        if (type != service && type != dial && type != "urn:lge:device:tv:1") continue;
        auto& ports = hosts[Text(winrt::to_hstring(ip))];
        if (type != dial) ports.lg = true;
        auto url = header(data, "location");
        auto prefix = std::string("http://") + ip + ":";
        if (!url.starts_with(prefix)) continue;
        char* tail = nullptr;
        auto port = strtoul(url.c_str() + prefix.size(), &tail, 10);
        if (port && port <= 65535 && !strcmp(tail, "/"))
            (type == dial ? ports.detail : ports.primary) = static_cast<unsigned short>(port);
    }
    std::vector<Device> devices;
    for (auto& [ip, ports] : hosts) if (ports.lg) {
        try {
            auto device = inspect(ip);
            try {
                if (ports.detail) describe(device, ports.detail);
                if (device.name.empty() && ports.primary) describe(device, ports.primary);
            } catch (...) {} // Метаданные необязательны для регистрации.
            devices.push_back(device);
        } catch (...) {} // Устройство не подтвердило протокол webOS.
    }
    return devices;
}
}

