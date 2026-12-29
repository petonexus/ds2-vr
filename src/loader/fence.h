// Runs code that may fault without taking the game down with it.
#pragma once

#include <windows.h>

#include <cstdint>

namespace ds2vr {

// The host subscribes once. The pointers live until the exception filter returns.
using Reporter = void (*)(EXCEPTION_POINTERS*) noexcept;
void ReportTo(Reporter report);

struct Fault {
    DWORD code = 0;              // the Windows exception, such as 0xC0000005 for a bad address
    std::uintptr_t address = 0;  // the instruction
    DWORD thread = 0;
};

// Runs body(context). False, with what happened in `fault`, when it faulted; the caller goes on as if it had returned.
// Locks the body held stay held and what it built stays built: what faulted once is not to be trusted again.
bool Fence(void (*body)(void*), void* context, Fault& fault) noexcept;

}  // namespace ds2vr
