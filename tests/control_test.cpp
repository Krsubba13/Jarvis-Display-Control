#include "state.hpp"

// По умолчанию тест только читает параметры. Изменения разрешаются явным
// аргументом. Каждая проверка завершается чтением восстановленного значения.
int main(int argc, char** argv) {
    using namespace webos;
    winrt::init_apartment();
    Network network;
    auto device = locate(selected());
    Client client(device);
    auto initial = readState(client);
    std::cout << "Volume=" << initial.volume.value_or(-1) << " brightness=" << initial.brightness.value_or(-1)
        << " mute=" << (initial.muted ? int(*initial.muted) : -1) << " HDMI=" << initial.inputs.size()
        << " power=" << winrt::to_string(initial.power) << std::endl;
    if (argc == 2 && std::string_view(argv[1]) == "--check-brightness" && initial.brightness) {
        if (!execute(client, initial, Action::brightness, *initial.brightness)) recordBrightnessRefusal(device,client.failure.code);
        std::cout << "Read only=" << brightnessReadOnly(device) << std::endl;
        return readState(client).brightness != initial.brightness;
    }
    if (argc != 2 || std::string_view(argv[1]) != "--write-test") return 0;
    for (auto action : {Action::volume, Action::mute, Action::brightness}) {
        auto get = [action](const State& s) -> int {
            if (action == Action::volume) return s.volume.value_or(-1);
            if (action == Action::brightness) return s.brightness.value_or(-1);
            return s.muted ? int(*s.muted) : -1;
        };
        auto state = readState(client);
        int before = get(state);
        if (before < 0) continue;
        int target = action == Action::mute ? !before : before ? before - 1 : 1;
        std::cout << "Before=" << before << " target=" << target << std::endl;
        try {
            auto accepted = execute(client, state, action, target);
            Sleep(600);
            int after = get(readState(client));
            std::cout << "Accepted=" << accepted << " actual=" << after << std::endl;
            if (!accepted && after == before) {
                if (action == Action::brightness) recordBrightnessRefusal(device,client.failure.code);
                continue;
            }
        } catch (...) {}
        bool restored = false;
        for (int attempt = 0; attempt < 2 && !restored; ++attempt) try {
            Client recovery(device);
            execute(recovery, state, action, before);
            Sleep(600);
            restored = get(readState(recovery)) == before;
        } catch (...) {}
        std::cout << "Restored=" << restored << std::endl;
        if (!restored) return 1;
    }
}
