#include "loader/fence.h"

#include <malloc.h>
#include <atomic>

namespace ds2vr {
namespace {

std::atomic<Reporter> g_report = nullptr;

// Runs at the instruction that faulted, before anything is undone.
LONG Note(EXCEPTION_POINTERS* info, Fault& fault) noexcept {
    const DWORD code = info->ExceptionRecord->ExceptionCode;
    if (code < 0x80000000) return EXCEPTION_CONTINUE_SEARCH;  // a message to a debugger, not a fault
    fault = {code, reinterpret_cast<std::uintptr_t>(info->ExceptionRecord->ExceptionAddress), GetCurrentThreadId()};
    if (auto report = g_report.load(); report && code != EXCEPTION_STACK_OVERFLOW) report(info);
    return EXCEPTION_EXECUTE_HANDLER;
}

}  // namespace

void ReportTo(Reporter report) { g_report = report; }

bool Fence(void (*body)(void*), void* context, Fault& fault) noexcept {
    __try {
        body(context);
        return true;
    } __except (Note(GetExceptionInformation(), fault)) {
        if (fault.code == EXCEPTION_STACK_OVERFLOW) _resetstkoflw();
        return false;
    }
}

}  // namespace ds2vr
