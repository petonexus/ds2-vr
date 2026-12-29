// Two threads take turns in a piece of work that was made for one of them.
#pragma once

#include <atomic>
#include <chrono>
#include <thread>

namespace core {

// The wait has an end: a call that faulted never gives its turn back, and the others must go on without it.
class Turn {
public:
    Turn(std::atomic_flag& busy, std::chrono::steady_clock::duration patience) noexcept
        : busy_(busy), waited_(busy.test_and_set(std::memory_order_acquire)), mine_(!waited_) {
        if (mine_) return;
        const auto end = std::chrono::steady_clock::now() + patience;
        while (!(mine_ = !busy_.test_and_set(std::memory_order_acquire)) && std::chrono::steady_clock::now() < end)
            std::this_thread::yield();
    }
    ~Turn() {
        if (mine_) busy_.clear(std::memory_order_release);
    }
    Turn(const Turn&) = delete;
    Turn& operator=(const Turn&) = delete;

    bool waited() const noexcept { return waited_; }  // another thread was inside
    bool mine() const noexcept { return mine_; }      // false: the wait ended first, and nobody is held

private:
    std::atomic_flag& busy_;
    bool waited_, mine_;
};

}  // namespace core
