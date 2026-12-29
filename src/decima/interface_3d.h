// The size of the texture that the game's 3D interface draws into: panels in the world, such as the load meter, name tags and
// signboards, each a ReplaceTextureToRenderTargetComponent. DS2 1.10.89.0, see the hook map.
#pragma once

#include <cstdint>
#include <optional>

#include "decima/signatures.h"

namespace decima {

// Creates the texture of one component, at TargetWidth × s by TargetHeight × s. RCX is the component and nothing else is
// passed. Two handlers call it, those of MsgEntityInit and MsgArtPartsCreated; neither reads its answer, but without an entity
// both return whatever it left in rax, so a hook passes that on untouched.
using InterfaceTextureSize = std::uint64_t(void* component);
inline constexpr Signature kInterfaceTextureSize{"3D interface: size of its texture",
                                                 "48 83 EC 48 48 8B 41 58 4C 8B D1 4C 8B 49 30 48 85 C0 74 07"};

// What the game reads to size the texture of one component, and the size it asks for.
struct InterfaceTarget {
    std::uint32_t width = 0, height = 0;                  // TargetWidth and TargetHeight of the component's resource
    float scale = 0;                                      // s
    bool own_scale = false;                               // s is from the component's own block, not the default one
    std::uint16_t created_width = 0, created_height = 0;  // at least 1: the game keeps nothing smaller
};

// The global that holds the object with the default scale, read from the code of the function that the signature found.
// Zero when the bytes there are not the ones read in this build.
std::uintptr_t DefaultScaleSlotAt(const void* function) noexcept;

// The default scale, 1.0 or 0.8333 by the options, from the object that the global points to. Nothing when it cannot be read.
std::optional<float> ReadDefaultScale(std::uintptr_t slot) noexcept;

// What the function reads for this component. The default scale is used only when the component has no block of its own.
// Nothing when the game could not read it either.
std::optional<InterfaceTarget> ReadInterfaceTarget(const void* component, std::uintptr_t default_slot) noexcept;

}  // namespace decima
