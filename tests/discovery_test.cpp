#include "discovery.hpp"
int main() {
    winrt::init_apartment();
    webos::Network network;
    SetConsoleOutputCP(CP_UTF8);
    // Проверяем границы данных до отправки сетевых запросов.
    if (webos::validId(L"../device") || webos::localAddress(L"127.0.0.1") ||
        webos::localAddress(L"example.org") || webos::localAddress(L"8.8.8.8")) return 2;
    if (webos::header("http/1.1 200 ok\r\nst: test\r\n\r\n", "st") != "test") return 3;
    auto devices = webos::discover();
    for (auto& d : devices) std::cout << winrt::to_string(d.label()) << (d.secure ? " WSS" : " WS") << '\n';
    return devices.empty();
}

