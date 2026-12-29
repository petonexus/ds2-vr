#include "loader/live/watch.h"

#include "loader/live/command.h"

namespace ds2vr {
namespace {

// Only the game's frame thread arms its own data breakpoint. Never touch a debugger's slots or stop another thread.
constexpr DWORD kArm = 0xe0422301, kClear = 0xe0422302;
struct Probe {
    DWORD64 address, flags;
    std::atomic<DWORD64> after = 0;
    std::atomic<bool> cancelled = false, armed = false;
};
thread_local Probe* g_request = nullptr;
thread_local std::shared_ptr<Probe> g_active;
thread_local DWORD64 g_dr0, g_dr6, g_dr7;

LONG CALLBACK Observe(EXCEPTION_POINTERS* info) {
    auto& cpu = *info->ContextRecord;
    const DWORD code = info->ExceptionRecord->ExceptionCode;
    if (code == kArm && g_request) {
        // A software exception may omit the debug-register block. Its bytes then contain unrelated stack data.
        if ((cpu.ContextFlags & CONTEXT_DEBUG_REGISTERS) != CONTEXT_DEBUG_REGISTERS) {
            cpu.Dr0 = cpu.Dr1 = cpu.Dr2 = cpu.Dr3 = cpu.Dr6 = cpu.Dr7 = 0;
        }
        if ((cpu.Dr7 & 0xff) == 0 && !g_active) {
            cpu.ContextFlags |= CONTEXT_DEBUG_REGISTERS;
            g_dr0 = cpu.Dr0;
            g_dr6 = cpu.Dr6;
            g_dr7 = cpu.Dr7;
            cpu.Dr0 = g_request->address;
            cpu.Dr6 &= ~1ULL;
            cpu.Dr7 = (cpu.Dr7 & ~0xf0000ULL) | g_request->flags | 1;
            g_request->armed = true;
        }
        return EXCEPTION_CONTINUE_EXECUTION;
    }
    if (!g_active || (code != kClear && (code != EXCEPTION_SINGLE_STEP || !(cpu.Dr6 & 1) ||
                                         cpu.Dr0 != g_active->address))) return EXCEPTION_CONTINUE_SEARCH;
    cpu.ContextFlags |= CONTEXT_DEBUG_REGISTERS;
    cpu.Dr0 = g_dr0;
    cpu.Dr6 = g_dr6;
    cpu.Dr7 = g_dr7;
    if (code == EXCEPTION_SINGLE_STEP) g_active->after = cpu.Rip;
    g_active->armed = false;
    return EXCEPTION_CONTINUE_EXECUTION;
}

void Clear() {
    if (g_active && g_active->armed) RaiseException(kClear, 0, 0, nullptr);
    g_active.reset();
}

}  // namespace

std::string Watch(Host& host, std::uintptr_t address, std::size_t width, std::size_t ms, bool access) {
    static std::mutex single;
    std::unique_lock lock(single, std::try_to_lock);
    if (!lock || IsDebuggerPresent()) return Refuse("another watch or debugger is active");
    static auto* handler = AddVectoredExceptionHandler(1, Observe);
    if (!handler) return Refuse("cannot observe exceptions");
    auto probe = std::make_shared<Probe>();
    probe->address = address;
    const DWORD64 length = width == 8 ? 2 : width - 1;
    probe->flags = (length << 18) | ((access ? 3ULL : 1ULL) << 16);
    std::string why;
    const auto limit = std::chrono::milliseconds(1000);
    const bool started = host.OnFrame([probe] {
        Clear();
        if (probe->cancelled) return;
        g_request = probe.get();
        RaiseException(kArm, 0, 0, nullptr);
        g_request = nullptr;
        if (probe->armed) g_active = probe;
    }, limit, why);
    if (!started) {
        probe->cancelled = true;
        return Refuse(why);
    }
    if (!probe->armed && !probe->after) return Refuse("no debug slot available");
    const auto end = GetTickCount64() + ms;
    while (probe->armed && GetTickCount64() < end) Sleep(1);
    if (!host.OnFrame([probe] { if (g_active == probe) Clear(); }, limit, why)) return Refuse(why);
    const auto pc = probe->after.load();
    if (!pc) return Refuse("no access seen on the frame thread");
    MEMORY_BASIC_INFORMATION info{};
    wchar_t path[2048]{};
    VirtualQuery(reinterpret_cast<void*>(pc), &info, sizeof info);
    if (info.Type == MEM_IMAGE) GetModuleFileNameW(static_cast<HMODULE>(info.AllocationBase), path, 2048);
    return core::Json().Add("ok", true).Add("after", pc).Add("module", Utf8(path))
        .Add("rva", pc - reinterpret_cast<DWORD64>(info.AllocationBase)).Text();
}

}  // namespace ds2vr
