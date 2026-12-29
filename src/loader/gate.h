// Every hooked function of the game goes through here, so the mod's code is never sewn into the game: the game jumps to a
// stub of ours, and the stub to the mod or back to the game, whichever the gate says at that moment.
#pragma once

#include <windows.h>

#include <atomic>
#include <chrono>
#include <cstdint>
#include <mutex>
#include <string>

namespace ds2vr {
namespace detail {

// Close must work without taking the mutex that protects hook installation and opening.
class GatePublication {
public:
    template <class Place, class Way>
    void Open(const Place* places, Way* ways, const std::atomic<std::size_t>& count) {
        if (faulted_ || closing_) return;
        open_ = true;
        if (faulted_ || closing_) {
            Close(places, ways, count);
            return;
        }
        for (std::size_t i = 0; i < count && open_; ++i) {
            if (void* detour = places[i].detour) ways[i] = detour;
        }
        // The faulting thread may have closed a route just before we published it.
        if (!open_ || faulted_) Close(places, ways, count);
    }

    template <class Place, class Way>
    void Close(const Place* places, Way* ways, const std::atomic<std::size_t>& count) noexcept {
        ++closing_;
        open_ = false;
        for (std::size_t i = 0; i < count; ++i) ways[i] = places[i].original;
        --closing_;
    }

    template <class Place, class Way>
    void Fault(const Place* places, Way* ways, const std::atomic<std::size_t>& count) noexcept {
        faulted_ = true;
        Close(places, ways, count);
    }

    bool open() const { return open_; }
    void ResetFault() { faulted_ = false; }

private:
    std::atomic<bool> open_ = false, faulted_ = false;
    std::atomic<unsigned> closing_ = 0;
};

}  // namespace detail

// The memory of a DLL.
struct Range {
    std::uintptr_t from = 0;
    std::size_t size = 0;
    bool Has(std::uintptr_t address) const { return address - from < size; }
};
Range RangeOf(HMODULE module);

// There is one, and it lives as long as the process: what it patched stays patched, pointing at the stubs.
class Gate {
public:
    Gate() = default;
    Gate(const Gate&) = delete;
    Gate& operator=(const Gate&) = delete;

    // Answers `target` with `detour` whenever the gate is open. `original` is written before the first call can arrive.
    bool Hook(void* target, void* detour, void** original, std::string& why);

    void Open();
    void Close() noexcept;  // callable from any thread without taking the hook mutex
    void Fault() noexcept;  // close and prevent reopening until this version is gone
    void Forget();          // the detours of a mod that is gone; closes too

    // Whether every thread left `module` within `limit`. Close first, or they keep coming.
    bool WaitUntilEmpty(const Range& module, std::chrono::milliseconds limit);

    bool Hooked(const void* target) const;  // now or by an earlier version: its first bytes are a jump of ours

    std::atomic<std::int32_t>& inside() { return inside_; }
    std::size_t hooked() const { return count_; }

private:
    static constexpr std::size_t kHooks = 512;  // a page of 8-byte stubs

    struct Place {
        void* target = nullptr;
        void* original = nullptr;
        std::atomic<void*> detour = nullptr;
    };

    bool MakeStubs(std::string& why);
    bool NobodyIn(const Range& module);

    std::mutex lock_;
    std::uint8_t* stubs_ = nullptr;      // kHooks times: jmp [way of the same number]
    std::atomic<void*>* ways_ = nullptr;  // where each stub jumps to
    Place places_[kHooks];
    std::atomic<std::size_t> count_ = 0;
    detail::GatePublication publication_;
    std::atomic<std::int32_t> inside_ = 0;
};

// Makes `target` jump to `stub` for the life of the process. `way` is set to what calls the function as it was, before
// the first jump can happen. In patch.cpp, the only file that knows the hooking library.
bool Patch(void* target, void* stub, std::atomic<void*>& way, std::string& why);

}  // namespace ds2vr
