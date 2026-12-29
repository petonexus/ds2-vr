// The only file that knows SafetyHook, and the only one that needs C++23.
#include <safetyhook.hpp>

#include "loader/gate.h"

namespace ds2vr {

bool Patch(void* target, void* stub, std::atomic<void*>& way, std::string& why) {
    auto made = safetyhook::InlineHook::create(target, stub, safetyhook::InlineHook::StartDisabled);
    if (!made) {
        why = "the function's first bytes cannot be moved (" + std::to_string(made.error().type) + ")";
        return false;
    }
    // Never destroyed: it would put the old bytes back while the game may be running them.
    auto* hook = new safetyhook::InlineHook(std::move(*made));
    way = hook->original<void*>();
    if (!hook->enable()) {
        delete hook;
        why = "the function cannot be changed";
        return false;
    }
    return true;
}

}  // namespace ds2vr
