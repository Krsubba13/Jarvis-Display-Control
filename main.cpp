#include "gateway.hpp"

int wmain(int argc, wchar_t** argv) {
    webos::Text mode = argc > 1 ? argv[1] : L"";
    if (mode == L"--list") {
        winrt::init_apartment();
        webos::Network network;
        SetConsoleOutputCP(CP_UTF8);
        for (auto& device : webos::discover())
            std::cout << winrt::to_string(device.label()) << (device.secure ? " WSS" : " WS") << '\n';
        return 0;
    }
    if (mode == L"--select" && argc == 3) return webos::runGateway(false, false, false, argv[2]);
    if (argc > 2 || (argc > 1 && mode != L"--probe" && mode != L"--repair")) {
        std::cerr << "Usage: LGWebOSGateway [--list | --select IPv4 | --probe | --repair]\n";
        return 2;
    }
    return webos::runGateway(mode == L"--probe", mode == L"--repair", false);
}
