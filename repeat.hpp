#pragma once
#include <atomic>
#include <memory>
#include <cstdint>
#include <optional>

namespace display {
enum class Media { brighter,dimmer,louder,quieter,mute };

// Состояние одного физического нажатия разделяется между потоком окна
// и исполнителем. Первая команда не отменяется быстрым отпусканием.
struct Hold {
    std::atomic_bool down{true}, busy{false};
};
struct Pulse {
    std::shared_ptr<Hold> hold{};
    bool repeated=false;
    bool cancelled() const { return repeated && hold && !hold->down.load(); }
    void complete() const { if(hold) hold->busy=false; }
};
struct Completion {
    Pulse pulse;
    ~Completion(){pulse.complete();}
};

// Отсчёт от фактической отправки исключает «догоняющие» повторы при
// медленном DDC/CI. На одно удержание допускается одна операция в работе.
class Repeater {
    std::shared_ptr<Hold> hold;
    Media key{};
    std::uint64_t next=0;
public:
    bool active() const {return bool(hold);}
    Media current() const {return key;}
    void stop() {
        if(hold) hold->down=false;
        hold.reset();
    }
    template<class Send>
    void press(Media value,std::uint64_t now,Send send) {
        if(active() && key==value) return;
        stop();
        key=value;
        next=now+300;
        hold=std::make_shared<Hold>();
        hold->busy=true;
        send(key,Pulse{hold,false});
    }
    template<class Send>
    void tick(std::uint64_t now,Send send) {
        if(!active() || key==Media::mute || now<next || hold->busy.exchange(true)) return;
        next=now+100;
        send(key,Pulse{hold,true});
    }
};
}
