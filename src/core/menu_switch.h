// A switch of the mod that he turns in the VR menu and a trial by its number (`game set own.place 1`). Both write the one number, so whoever
// spoke last counts, whoever reads the number sees it, and the menu's row shows what holds. The number it starts with stands where the host
// gives the value (ds2/vr.cpp), and nothing is kept: a new version brings its own.
#pragma once

#include <atomic>

namespace core {

// From any thread.
class MenuSwitch {
public:
    MenuSwitch() : MenuSwitch(true) {}
    explicit MenuSwitch(bool alone) : alone_(alone), on_(alone) {}  // `alone`: how it stands without a host
    // The number is the host's, which gives it out to be read. It is no constant, and this is the one place where the mod writes it.
    MenuSwitch& operator=(const std::atomic<double>* value) {
        on_ = alone_;
        value_.store(const_cast<std::atomic<double>*>(value), std::memory_order_release);
        return *this;
    }
    bool On() const {
        const auto* value = value_.load(std::memory_order_acquire);
        return value ? value->load(std::memory_order_relaxed) != 0 : on_.load(std::memory_order_relaxed);
    }
    void Turn(bool on, double as = 1) {  // `as`: the number that On stands for
        if (auto* value = value_.load(std::memory_order_acquire)) value->store(on ? as : 0);
        else on_ = on;
    }

private:
    const bool alone_;
    std::atomic<std::atomic<double>*> value_ = nullptr;
    std::atomic<bool> on_;
};

}  // namespace core
