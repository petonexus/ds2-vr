// The same native arguments go to FSR and to DLSS in 1.10.89.0.
#pragma once

#include <array>
#include <atomic>
#include <cstdint>
#include <string>

#include "decima/fsr_choice.h"
#include "decima/fsr_pair.h"

namespace decima::dlss {
bool FsrOnly(const void* game) noexcept;
bool RadeonReady(const void* game) noexcept;
std::string FsrState(const void* game);
}

namespace decima::fsr {

inline constexpr Signature kUpscale{
    "UpscalerEvaluate", "44 89 4C 24 20 4C 89 44 24 18 55 53 56 57 41 54 41 55 41 56 41 57 48 8D AC 24 68 FF FF FF"};
inline constexpr dlss::Options kFsr{5, 0};
// Set only by the live development DLL. An installed player never has a trial provider.
inline std::atomic<bool (*)() noexcept> simulator{nullptr};
bool NativeTrial() noexcept;

struct Inputs {
    dlss::Size drawn;
    std::array<float, 2> jitter, motion;
    float seconds;
    std::array<float, 2> planes;
    float fov, metres, sharpness;
    std::array<std::uint8_t, 8> flags;
    dlss::Picture exposure, composition;
};

Inputs Decode(const dlss::Arguments& arguments) noexcept;
bool Available(const void* upscaler) noexcept;

// Original constants, before applying the right eye's correction.
std::optional<Frame> LocalFrame(const Inputs& inputs, const dlss::Constants& original, dlss::Size drawn, dlss::Size shown,
                                const sky::Stereo& camera, std::uint64_t draw, std::uint64_t generation, bool restart) noexcept;

}  // namespace decima::fsr
