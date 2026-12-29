#pragma once
#include "state.hpp"
#include "wake.hpp"
#include "remote.hpp"
#include <set>

namespace webos {
// Интерфейс не зависит от окна и сообщений Win32. Единственный владелец
// Controller последовательно обрабатывает команды и возвращает копию снимка.
struct Snapshot {
    Device device;
    std::vector<Device> devices;
    State state;
    bool online = false, canWake = false, connecting = false, failed = false;
    ULONGLONG discoveryTime=0;
    Text status, brightnessReason;
    bool writable = false;
    std::set<Action> denied;
};

class Controller {
    std::unique_ptr<Client> client;
    std::unique_ptr<Transport> remote;
    ULONGLONG noticeUntil = 0;
    std::string mac;
    Snapshot view;
    bool paused = false;
public:
    Controller() {
        view.device = selected();
        if (!view.device.uuid.empty()) {
            try { mac = KeyStore(storageDirectory() / (view.device.uuid + L".mac")).load(); }
            catch (...) {}
            view.canWake = mac.size() == 6;
        }
    }
    const Snapshot& snapshot() const { return view; }

    void disconnect() {
        remote.reset();
        client.reset();
        view.writable = false;
        view.brightnessReason.clear();
        noticeUntil = 0;
        view.online = false;
        view.state = {};
        view.status = L"Нет связи · повторное подключение";
    }

    // Выполняется в том же потоке, что refresh и сохранение привязки.
    // После сброса пустой UUID останавливает автоматические переподключения.
    void forget(const Text& id){
        eraseProfile(storageDirectory(),id);
        std::erase_if(view.devices,[&](auto& d){return d.uuid==id;});
        if(view.device.uuid!=id)return;
        disconnect();
        auto remaining=std::move(view.devices);
        view={};view.devices=std::move(remaining);
        mac.clear();paused=false;
    }

    void scan() {
        view.devices = discover();
        view.discoveryTime=GetTickCount64();
        for (auto& found : view.devices)
            if (found.uuid == view.device.uuid && (!view.device.secure || found.secure)) {
                view.device.name = found.name;
                view.device.model = found.model;
                if (!client) view.device.ip = found.ip;
            }
        view.status = view.devices.empty() ? L"Телевизоры не найдены" : L"Найдено устройств: " + std::to_wstring(view.devices.size());
    }

    void choose(Device device) {
        disconnect();
        paused = false;
        view.failed=false;
        if (view.device.uuid != device.uuid) {
            view.denied.clear();
            mac.clear();
            view.canWake = false;
        }
        view.device = device;
        refresh();
    }

    // Опрос восстанавливает только соединение. Команды управления после
    // обрыва не воспроизводятся, так как их результат мог уже примениться.
    void refresh() {
        if (view.device.uuid.empty()) { view.status = L"Выберите телевизор"; return; }
        if (paused) return;
        try {
            if (!client) {
                view.device = locate(view.device);
                client = std::make_unique<Client>(view.device);
                try {
                    auto current = captureMac(view.device);
                    if (!current.empty()) mac = current;
                } catch (...) {}
                view.canWake = mac.size() == 6;
            }
            view.state = readState(*client);
            if (int code = brightnessRestriction(view.device)) {
                view.denied.insert(Action::brightness);
                view.writable = false;
                view.brightnessReason = explanation(classifyCode(code));
            } else view.denied.erase(Action::brightness);
            if (!view.state.brightness) {
                view.writable = false;
                view.brightnessReason = explanation(view.state.pictureError);
            }
            view.online = true;
            view.failed=false;
            if (GetTickCount64() < noticeUntil) return;
            view.status = view.device.secure ? L"Подключено · WSS" : L"Подключено · WS";
            if (view.state.inputError.kind != Fault::none) view.status = L"HDMI · " + explanation(view.state.inputError);
            else if (view.state.power == L"Active") view.status += L" · Включён";
            else if (!view.state.power.empty()) view.status += L" · " + view.state.power;
        } catch (const std::runtime_error& error) {
            disconnect();
            view.failed=std::string_view(error.what())!="offline";
            if (std::string_view(error.what()) == "rejected") {
                paused = true;
                view.status = L"Отказ LG · выберите ТВ снова";
            }
        } catch (...) { disconnect(); view.failed=true; }
    }

    void powerOn() {
        if (!view.online && view.canWake)
            view.status = wake(mac) ? L"Отправлен Wake-on-LAN" : L"Ошибка Wake-on-LAN";
    }

    // Сообщение должно пережить несколько циклов синхронизации, чтобы
    // пользователь успел увидеть причину отказа, не останавливая опрос.
    void notice(Text message) {
        view.status = std::move(message);
        noticeUntil = GetTickCount64() + 7000;
    }

    void rejectBrightness(Failure failure) {
        view.writable = false;
        view.brightnessReason = explanation(failure);
        notice(L"Яркость · " + view.brightnessReason);
        if (failure.kind == Fault::permission || failure.kind == Fault::missing) {
            view.denied.insert(Action::brightness);
            recordBrightnessRefusal(view.device, failure.code);
        }
    }

    // Проверка запускается пользователем. Берём свежее значение, чтобы
    // не переписать устаревшим снимком изменение от физического пульта.
    void checkBrightness() {
        if (!client || !view.online) return;
        auto current = readState(*client);
        if (!current.brightness) { rejectBrightness(current.pictureError); return; }
        if (!execute(*client,current,Action::brightness,*current.brightness)) {
            rejectBrightness(client->failure);
            return;
        }
        view.state = readState(*client);
        if (view.state.brightness != current.brightness) { rejectBrightness({}); return; }
        recordBrightnessRefusal(view.device,0);
        view.denied.erase(Action::brightness);
        view.brightnessReason.clear();
        view.writable = true;
        notice(L"LG принял команду записи");
    }

    void button(const Text& key) {
        if (!client || !view.online) return;
        try {
            if (!remote) remote = openRemote(*client,view.device);
            if (!remote) { notice(L"Пульт · " + explanation(client->failure)); return; }
            sendButton(*remote,key);
        } catch (...) {
            remote.reset();
            notice(L"Пульт недоступен · повторите");
            return;
        }
        // Пульт не выдаёт подтверждения изменения параметра. Обновляем
        // цифры исключительно по данным службы настроек.
        Sleep(180);
        refresh();
    }

    void apply(Action action, int value, const Text& input) {
        if (!view.online || !client || view.denied.contains(action)) return;
        if (action == Action::brightness && !view.writable) return;
        if (!execute(*client, view.state, action, value, input)) {
            auto failure = client->failure;
            if (action == Action::brightness) rejectBrightness(failure);
            else {
                // Отказ одного порта не должен блокировать все остальные.
                if (action != Action::input) view.denied.insert(action);
                notice((action == Action::input ? L"HDMI · " : L"") + explanation(failure));
            }
            return;
        }
        if (action == Action::off) { disconnect(); return; }
        // Ответ switchInput означает приём запроса. Для подтверждения
        // перехода ждём, пока изменится фактическое приложение переднего плана.
        int attempts = action == Action::input ? 12 : action == Action::brightness ? 4 : 1;
        for (int i = 0; i < attempts; ++i) {
            Sleep(300);
            refresh();
            if (!view.online) return;
            if (action == Action::input && view.state.activeInput != input) continue;
            if (action == Action::brightness && view.state.brightness != value) continue;
            return;
        }
        if (action == Action::brightness) rejectBrightness({});
        else notice(L"LG не подтвердил смену HDMI");
    }
};
}
