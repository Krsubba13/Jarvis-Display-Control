#pragma once
#include "controller.hpp"
#include "repeat.hpp"
#include <thread>
#include <mutex>
#include <deque>
#include <condition_variable>

namespace webos {
// Граница между GUI и шлюзом. Окно передаёт значения, без указателей на
// элементы управления. Сеть и объекты WinRT принадлежат рабочему потоку.
enum class Task { scan, select, manual, change, wake, poll, button, verify, media, forget };
struct Job {
    Task task;
    Device device{};
    Action action{};
    int value = 0;
    Text argument{};
    display::Pulse pulse{};
};
constexpr UINT updated = WM_APP + 2;
constexpr UINT forgetResult=WM_APP+111;
constexpr UINT mediaResult=WM_APP+12;
// Для фоновой команды другому ТВ открываем только подтверждённое ранее
// соединение. Не меняем выбранный телевизор и не инициируем новое сопряжение.
inline std::optional<int> mediaCommand(Controller& controller,const Job& job) {
    auto& view=controller.snapshot();
    bool main=view.device.uuid==job.device.uuid;
    std::unique_ptr<Client> other;
    State state;
    if(main) {
        controller.refresh();
        if(!view.online) return {};
        state=view.state;
    } else {
        const auto& d=job.device;
        if(!validId(d.uuid) || !localAddress(d.ip)) return {};
        auto root=storageDirectory();
        if(!d.secure && std::filesystem::exists(root/(d.uuid+L".wss"))) return {};
        KeyStore store(root/(d.uuid+L".dpapi"));
        auto key=store.load();
        if(key.empty()) return {};
        Transport channel(d.ip.c_str(),d.secure);
        if(identify(channel)!=d.uuid || registerDevice(channel,store,key)!=Registration::accepted) return {};
        other=std::make_unique<Client>(std::move(channel));
        state=readState(*other);
    }
    int target=0;
    if(job.action==Action::mute && state.muted) target=!*state.muted;
    else if(job.action==Action::volume && state.volume) target=std::clamp(*state.volume+job.value,0,100);
    else if(job.action==Action::brightness && state.brightness && main && view.writable)
        target=std::clamp(*state.brightness+job.value,0,100);
    else return {};
    if(job.pulse.cancelled()) return {};
    if(main) {
        controller.apply(job.action,target,L"");
        if(!view.online) return {};
        state=view.state;
    } else {
        if(!execute(*other,state,job.action,target)) return {};
        Sleep(250);
        state=readState(*other);
    }
    if(job.action==Action::mute && state.muted && int(*state.muted)==target) return target;
    if(job.action==Action::volume && state.volume==target) return target;
    if(job.action==Action::brightness && state.brightness==target) return target;
    return {};
}

class Worker {
    std::mutex lock;
    std::condition_variable signal;
    std::deque<Job> jobs;
    Snapshot result;
    // Подписываемся на ближайший результат SSDP, даже если опрос уже идёт.
    // Снимок сохраняется отдельно, чтобы следующий poll не затёр ответ до WM_APP.
    unsigned requestedScan=0, completedScan=0;
    bool scanning=false, scanFailed=false;
    std::vector<Device> searchResults;
    void finishScan(const Snapshot& snapshot,bool failed){
        std::lock_guard guard(lock);
        scanning=false;
        if(!requestedScan)return;
        searchResults.clear();
        if(!failed)searchResults=snapshot.devices;
        scanFailed=failed;
        completedScan=requestedScan;
        requestedScan=0;
    }
    bool stopping = false;
    bool visible = false;
    std::thread thread;

    void run(HWND window) {
        auto publish = [&](Snapshot data) {
            std::lock_guard guard(lock);
            if (stopping) return;
            result = std::move(data);
            PostMessageW(window, updated, 0, 0);
        };
        try {
            winrt::init_apartment();
            Network network;
            Controller controller;
            post({Task::scan});
            for (;;) {
                Job job{Task::poll};
                {
                    std::unique_lock guard(lock);
                    auto seconds = !controller.snapshot().online ? 8 : visible ? 2 : 20;
                    signal.wait_for(guard, std::chrono::seconds(seconds), [&]{return stopping || !jobs.empty();});
                    if (stopping) return;
                    if (!jobs.empty()) { job = std::move(jobs.front()); jobs.pop_front(); }
                    if(job.task==Task::scan)scanning=true;
                }
                display::Completion finish{job.pulse};
                if(job.pulse.cancelled()) continue;
                try {
                    auto current = controller.snapshot();
                    if (job.task == Task::scan || job.task == Task::manual || job.task == Task::select ||
                        (job.task==Task::poll && !current.online && !current.failed && !current.device.uuid.empty())) {
                        current.connecting=true;
                        if(job.task==Task::select || job.task==Task::manual) {
                            current.online=false;
                            current.state={};
                            current.failed=false;
                            if(job.task==Task::select) current.device=job.device;
                        }
                        current.status = job.task == Task::scan ? L"Поиск в локальной сети…" : L"Подключение · проверьте экран ТВ";
                        publish(current);
                    }
                    switch (job.task) {
                    case Task::scan:
                        controller.scan();
                        finishScan(controller.snapshot(),false);
                        // Не задерживаем выдачу списка на время повторного входа в LG.
                        publish(controller.snapshot());
                        if (!controller.snapshot().device.uuid.empty()) controller.refresh();
                        break;
                    case Task::forget:
                        controller.forget(job.argument);
                        publish(controller.snapshot());
                        PostMessageW(window,forgetResult,TRUE,0);
                        continue;
                    case Task::select: controller.choose(job.device); break;
                    case Task::manual: controller.choose(inspect(job.argument)); break;
                    case Task::wake:
                        if (current.device.uuid == job.device.uuid) controller.powerOn();
                        break;
                    case Task::change:
                        // Запоздалое действие от старой панели нельзя применить к другому ТВ.
                        if (current.device.uuid == job.device.uuid)
                            controller.apply(job.action, job.value, job.argument);
                        break;
                    case Task::button:
                        if (current.device.uuid == job.device.uuid) controller.button(job.argument);
                        break;
                    case Task::verify:
                        if (current.device.uuid == job.device.uuid) controller.checkBrightness();
                        break;
                    case Task::media: {
                        std::optional<int> actual;
                        try { actual=mediaCommand(controller,job); } catch(...) {}
                        if(!job.pulse.cancelled()) PostMessageW(window,mediaResult,WPARAM(job.action),actual.value_or(-1));
                        break;
                    }
                    case Task::poll:
                        if (!current.device.uuid.empty()) controller.refresh();
                        break;
                    }
                    publish(controller.snapshot());
                } catch (...) {
                    if(job.task==Task::forget){PostMessageW(window,forgetResult,FALSE,0);continue;}
                    if(job.task==Task::scan)finishScan(controller.snapshot(),true);
                    if (job.task == Task::change) controller.disconnect();
                    auto failed = controller.snapshot();
                    failed.failed=true;
                    failed.status = job.task == Task::manual ? L"Проверьте IP и доступность LG" : L"Ошибка обмена с LG";
                    publish(failed);
                }
            }
        } catch (...) {
            Snapshot failed;
            failed.status = L"Ошибка запуска шлюза";
            publish(failed);
        }
    }
public:
    void start(HWND window) { thread = std::thread([this,window]{ run(window); }); }
    void search(unsigned ticket){
        std::lock_guard guard(lock);
        requestedScan=ticket;
        if(!scanning && std::none_of(jobs.begin(),jobs.end(),[](auto& j){return j.task==Task::scan;})){
            jobs.push_front({Task::scan});
            signal.notify_one();
        }
    }
    bool readSearch(unsigned ticket,std::vector<Device>& found,bool& failed){
        std::lock_guard guard(lock);
        if(!ticket || completedScan!=ticket)return false;
        found=searchResults;
        failed=scanFailed;
        return true;
    }
    void forget(const Text& id){
        std::lock_guard guard(lock);
        jobs.push_back({Task::forget,{},Action{},0,id});
        signal.notify_one();
    }
    void post(Job job) {
        std::lock_guard guard(lock);
        if (jobs.size() < 12) jobs.push_back(std::move(job));
        else job.pulse.complete();
        signal.notify_one();
    }
    void show(bool open) {
        { std::lock_guard guard(lock); visible = open; }
        if (open) post({Task::poll});
    }
    Snapshot read() { std::lock_guard guard(lock); return result; }
    void stop() {
        { std::lock_guard guard(lock); stopping = true; }
        signal.notify_one();
        if (thread.joinable()) thread.join();
    }
};
}
