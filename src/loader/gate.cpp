#include "loader/gate.h"

#include <algorithm>
#include <vector>

namespace ds2vr {
namespace {

constexpr std::size_t kPage = 4096;
constexpr std::size_t kStub = 8;

// Every thread of this process but the caller's. False when the list is not to be trusted. The documented way, a toolhelp snapshot, walks every process of the
// computer: 40 ms here, against less than one.
bool OtherThreads(std::vector<HANDLE>& threads) {
    using Next = LONG(NTAPI*)(HANDLE process, HANDLE after, ACCESS_MASK, ULONG attributes, ULONG flags, HANDLE* thread);
    static const auto next = reinterpret_cast<Next>(GetProcAddress(GetModuleHandleW(L"ntdll.dll"), "NtGetNextThread"));
    constexpr ACCESS_MASK kAccess = THREAD_SUSPEND_RESUME | THREAD_GET_CONTEXT | THREAD_QUERY_LIMITED_INFORMATION;
    HANDLE own = nullptr;
    for (HANDLE at = nullptr; next && next(GetCurrentProcess(), at, kAccess, 0, 0, &at) >= 0;) {
        if (GetThreadId(at) == GetCurrentThreadId()) {
            own = at;  // closed last: the walk goes on from it
        } else {
            threads.push_back(at);
        }
    }
    if (own) CloseHandle(own);
    return own != nullptr;
}

}  // namespace

Range RangeOf(HMODULE module) {
    if (!module) return {};
    const auto* base = reinterpret_cast<const std::uint8_t*>(module);
    const auto* nt = reinterpret_cast<const IMAGE_NT_HEADERS64*>(
        base + reinterpret_cast<const IMAGE_DOS_HEADER*>(base)->e_lfanew);
    return {reinterpret_cast<std::uintptr_t>(base), nt->OptionalHeader.SizeOfImage};
}

// One page of stubs that nothing can write to, and after it one page with the place each of them jumps to.
bool Gate::MakeStubs(std::string& why) {
    if (stubs_) return true;
    auto* pages = static_cast<std::uint8_t*>(
        VirtualAlloc(nullptr, kPage + kHooks * sizeof(void*), MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE));
    if (!pages) {
        why = "no memory for the hooks";
        return false;
    }
    // jmp [rip + kPage - 6]: the way of stub n is one page after stub n, because both are 8 bytes long.
    static_assert(kStub == sizeof(void*) && kHooks * kStub == kPage);
    const std::uint32_t distance = kPage - 6;
    for (std::size_t i = 0; i < kHooks; ++i) {
        std::uint8_t* stub = pages + i * kStub;
        stub[0] = 0xFF;
        stub[1] = 0x25;
        memcpy(stub + 2, &distance, sizeof distance);
        stub[6] = stub[7] = 0xCC;
    }
    DWORD before = 0;
    if (!VirtualProtect(pages, kPage, PAGE_EXECUTE_READ, &before)) {
        VirtualFree(pages, 0, MEM_RELEASE);
        why = "Windows refuses the code of the hooks";
        return false;
    }
    FlushInstructionCache(GetCurrentProcess(), pages, kPage);
    ways_ = reinterpret_cast<std::atomic<void*>*>(pages + kPage);
    stubs_ = pages;
    return true;
}

bool Gate::Hook(void* target, void* detour, void** original, std::string& why) {
    const std::lock_guard lock(lock_);
    if (!target || !detour) {
        why = "nothing to hook";
        return false;
    }
    const std::size_t count = count_;
    std::size_t at = 0;
    while (at < count && places_[at].target != target) ++at;
    if (at == count) {
        if (count == kHooks) {
            why = "too many hooks";
            return false;
        }
        if (!MakeStubs(why) || !Patch(target, stubs_ + at * kStub, ways_[at], why)) return false;
        places_[at].target = target;
        places_[at].original = ways_[at];
        count_ = count + 1;
    }
    *original = places_[at].original;
    places_[at].detour = detour;
    if (publication_.open()) ways_[at] = detour;
    if (!publication_.open()) ways_[at] = places_[at].original;  // closed by another thread just now
    return true;
}

bool Gate::Hooked(const void* target) const {
    const std::size_t count = count_;
    return std::any_of(places_, places_ + count, [target](const Place& place) { return place.target == target; });
}

void Gate::Open() {
    const std::lock_guard lock(lock_);
    publication_.Open(places_, ways_, count_);
}

void Gate::Close() noexcept { publication_.Close(places_, ways_, count_); }

void Gate::Fault() noexcept { publication_.Fault(places_, ways_, count_); }

void Gate::Forget() {
    const std::lock_guard lock(lock_);
    Close();
    for (std::size_t i = 0; i < count_; ++i) places_[i].detour = nullptr;
    publication_.ResetFault();
}

bool Gate::WaitUntilEmpty(const Range& module, std::chrono::milliseconds limit) {
    const auto deadline = std::chrono::steady_clock::now() + limit;
    DWORD pause = 1;
    while (inside_ != 0 || !NobodyIn(module)) {
        const auto now = std::chrono::steady_clock::now();
        if (now >= deadline) return false;
        // Repeated snapshots suspend the very thread that needs to retire a few last instructions.
        // Give it a scheduling quantum before trying again, without extending the caller's deadline.
        const auto left = std::chrono::ceil<std::chrono::milliseconds>(deadline - now);
        Sleep((std::min)(pause, static_cast<DWORD>(left.count())));
        if (pause < 64) pause *= 2;
    }
    return true;
}

// Whether no thread is in `module`, neither counted inside nor at one of its instructions. The gate is closed, so a thread
// seen outside cannot come in again: looking at them one after the other is enough. One that stands on a stub is no danger
// either: its only instruction has not read the way yet, and will find it closed.
//
// Never stop a second thread before the first goes on. GetThreadContext waits until the thread has really stopped, and one
// inside the graphics driver may first need another thread to finish: with that one stopped too, the game froze for good.
bool Gate::NobodyIn(const Range& module) {
    std::vector<HANDLE> threads;
    if (!OtherThreads(threads)) return false;

    bool empty = true;
    for (HANDLE thread : threads) {
        if (empty && SuspendThread(thread) != static_cast<DWORD>(-1)) {  // else it has ended
            // Until ResumeThread it may hold any lock, the heap's too: no call that could want one. A thread counted inside
            // cannot leave while it is stopped, so a count of zero now speaks for it.
            alignas(16) CONTEXT context;
            context.ContextFlags = CONTEXT_CONTROL;
            if (GetThreadContext(thread, &context) && module.Has(context.Rip)) empty = false;
            if (inside_ != 0) empty = false;
            ResumeThread(thread);
        }
        CloseHandle(thread);
    }
    return empty && inside_ == 0;
}

}  // namespace ds2vr
