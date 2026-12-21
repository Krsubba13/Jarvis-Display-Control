#include "remote.hpp"
#include "state.hpp"
using namespace webos;
int main(int argc, char** argv) try {
    winrt::init_apartment();
    if (argc == 2 && std::string_view(argv[1]) == "--local") {
        // Проверяем обработку ответов без обращения к телевизору.
        if (classify(JsonObject::Parse(LR"({"error":"401 insufficient permissions"})")).kind != Fault::permission) return 4;
        if (classify(JsonObject::Parse(LR"({"payload":{"errorCode":404}})")).kind != Fault::missing) return 5;
        Device sample{};
        sample.ip = L"example.invalid";
        sample.secure = true;
        if (remoteResource(sample,L"wss://example.invalid:3001/resources/test") != L"/resources/test") return 6;
        for (auto url : {L"ws://example.invalid:3000/resources/test",L"wss://other.invalid:3001/resources/test"}) {
            try { remoteResource(sample,url); return 7; } catch (const std::runtime_error&) {}
        }
        std::cout << "Remote validation OK\n";
        return 0;
    }
    Network network;
    auto device = locate(selected());
    Client client(device);
    auto before = readState(client);
    auto remote = openRemote(client,device);
    if (!remote) return 1;
    std::cout << "Remote WebSocket connected\n";
    if (argc == 2 && std::string_view(argv[1]) == "--menu") {
        sendButton(*remote,L"MENU");
        Sleep(1800);
        sendButton(*remote,L"BACK");
        Sleep(750);
        std::cout << "MENU and BACK sent\n";
    }
    auto after = readState(client);
    if (before.activeInput != after.activeInput || before.brightness != after.brightness || before.backlight != after.backlight) return 2;
    std::cout << "Input and brightness unchanged\n";
    return 0;
} catch (...) { std::cerr << "Remote test failed\n"; return 3; }
