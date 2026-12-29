// Finds a function of the game by the bytes of its row in the hook map. A hooked function no longer begins with its own
// bytes, so they are looked up in the file that the game was started from and then compared with the memory.
#pragma once

#include <string>

#include "decima/signatures.h"

namespace ds2vr {

class Gate;

// Null, with the reason in `why`, unless they match exactly once and the running game has them too, or our own hook.
void* Find(const decima::Signature& signature, const Gate& gate, std::string& why);

}  // namespace ds2vr
