#include "controller.hpp"
int main() {
    using namespace webos;
    winrt::init_apartment();
    Network network;
    Controller controller;
    auto saved = selected();
    if (saved.uuid.empty()) return 1;
    // Подмена UUID при неизменном IP должна остановить регистрацию до отправки ключа.
    auto other = saved;
    other.uuid[0] = other.uuid[0] == L'0' ? L'1' : L'0';
    try { connectDevice(other); return 6; }
    catch (const std::runtime_error& error) {
        if (std::string_view(error.what()) != "identity") return 7;
    }
    if (selected().uuid != saved.uuid) return 8;
    std::cout << "Identity mismatch rejected\n";
    controller.scan();
    auto& view = controller.snapshot();
    if (view.devices.empty()) return 2;
    // Имитируем устаревший адрес без изменения сетевых настроек телевизора.
    saved.ip.clear();
    controller.choose(saved);
    if (!view.online || view.device.uuid != saved.uuid) return 3;
    std::cout << "Relocation OK, MAC available=" << view.canWake << std::endl;
    controller.disconnect();
    if (view.online) return 4;
    controller.refresh();
    if (!view.online || view.device.uuid != saved.uuid || !view.state.volume) return 5;
    if (brightnessReadOnly(view.device) && !view.denied.contains(Action::brightness)) return 9;
    std::cout << "Reconnect OK\n";
}

