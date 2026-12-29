#pragma once

#include "core/live.h"
#include "decima/signatures.h"

namespace ds2 {

// Where the running game has this function. Null when its bytes are not there exactly once.
inline void* Find(const live::Host& host, const decima::Signature& signature) {
    return host.find(signature.name.data(), signature.pattern.data());
}

}  // namespace ds2
