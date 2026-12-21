#pragma once
#include "monitor_gateway.hpp"
#include <thread>
#include <mutex>
#include <condition_variable>
#include <deque>
namespace monitor {
constexpr UINT updated=WM_APP+10;
enum class Operation { scan,poll,write };
struct Command {
    Operation operation;
    Text id{};
    Feature key{};
    int value=0;
    bool relative=false;
    display::Pulse pulse{};
};
struct Response {
    std::vector<Device> devices;
    Command command{Operation::poll};
    std::optional<int> actual;
};

// Независимая очередь не ждёт SSDP или сетевых тайм-аутов телевизора.
// Результаты содержат копии данных без HANDLE и ссылок на объекты потока.
class Worker {
    std::thread thread;
    std::mutex lock;
    std::condition_variable signal;
    std::deque<Command> jobs;
    std::deque<Response> results;
    bool closing=false;
    void run(HWND owner) {
        Gateway gateway;
        for(;;) {
            Command cmd{};
            {
                std::unique_lock guard(lock);
                signal.wait(guard,[&]{return closing || !jobs.empty();});
                if(closing) return;
                cmd=std::move(jobs.front());
                jobs.pop_front();
            }
            display::Completion finish{cmd.pulse};
            if(cmd.pulse.cancelled()) continue;
            Response reply;
            reply.command=cmd;
            try {
                if(cmd.operation==Operation::scan) gateway.scan();
                else if(cmd.operation==Operation::poll) {
                    if(!cmd.id.empty()) gateway.refresh(cmd.id);
                    else for(auto& d:gateway.devices()) gateway.refresh(d.id);
                }
                else {
                    reply.actual=gateway.set(cmd.id,cmd.key,cmd.value,cmd.relative,cmd.pulse);
                    if(!reply.actual && cmd.pulse.cancelled()) continue;
                    if(!reply.actual) gateway.refresh(cmd.id);
                }
                reply.devices=gateway.devices();
            } catch(...) {}
            std::lock_guard guard(lock);
            if(closing) return;
            results.push_back(std::move(reply));
            PostMessageW(owner,updated,0,0);
        }
    }
public:
    void start(HWND owner) {
        thread=std::thread([this,owner]{run(owner);});
        post({Operation::scan});
    }
    void post(Command cmd) {
        std::lock_guard guard(lock);
        if(cmd.operation==Operation::scan) {
            // После изменения топологии уже поставленные в очередь команды
            // могут ссылаться на старые дескрипторы. Не воспроизводим их.
            for(auto& pending:jobs) pending.pulse.complete();
            jobs.clear();
        }
        if(cmd.operation==Operation::poll && !jobs.empty()) return;
        if(jobs.size()<20) jobs.push_back(std::move(cmd));
        else cmd.pulse.complete();
        signal.notify_one();
    }
    std::optional<Response> take() {
        std::lock_guard guard(lock);
        if(results.empty()) return {};
        auto result=std::move(results.front());
        results.pop_front();
        return result;
    }
    void stop() {
        { std::lock_guard guard(lock); closing=true; }
        signal.notify_one();
        if(thread.joinable()) thread.join();
    }
};
}
