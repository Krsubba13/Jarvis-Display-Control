#include "state.hpp"
using namespace webos;

// Отдельный живой тест. Разрешаем переход только между подключёнными
// портами. Перед началом запоминаем активный вход для обязательного возврата.
bool waitForInput(Client& client, const Text& expected) {
    for (int i = 0; i < 12; ++i) {
        Sleep(400);
        if (readState(client).activeInput == expected) return true;
    }
    return false;
}
int main(int argc, char** argv) try {
    winrt::init_apartment();
    Network network;
    auto device = locate(selected());
    Client client(device);
    auto before = readState(client);
    Text original = before.activeInput;
    if (original.empty()) return 1;
    auto list = client.request(L"tv/getExternalInputList").GetNamedArray(L"devices");
    Text target;
    for (unsigned i=0; i<list.Size(); ++i) {
        auto item = list.GetObjectAt(i);
        Text id(item.GetNamedString(L"id"));
        if (id.starts_with(L"HDMI") && id != original && item.GetNamedBoolean(L"connected",false)) {
            target = id;
            break;
        }
    }
    std::cout << "Initial=" << winrt::to_string(original) << " target=" << winrt::to_string(target) << std::endl;
    if (argc == 1) return 0;
    if (argc != 2 || std::string_view(argv[1]) != "--switch" || target.empty()) return 2;
    bool switched = false;
    try {
        bool accepted = execute(client,before,Action::input,0,target);
        std::cout << "Switch response=" << accepted << " error=" << client.failure.code << std::endl;
        switched = waitForInput(client,target);
        std::cout << "Target verified=" << switched << std::endl;
    } catch (...) {}
    for (int i=0;i<3;i++) try {
        Client recovery(device);
        if (readState(recovery).activeInput != original) execute(recovery,before,Action::input,0,original);
        if (waitForInput(recovery,original)) {
            std::cout << "Restored=" << winrt::to_string(original) << std::endl;
            return switched ? 0 : 3;
        }
    } catch (...) {}
    std::cerr << "Restoration failed\n";
    return 4;
} catch (...) { return 5; }
