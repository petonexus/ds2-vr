// The haze of a pair of eyes keeps one history for both (DS2 1.10.89.0). The blend of each view takes in the history of
// the frame before when the state's stamp says it is that frame's, and both views write the same targets. So the first
// eye takes in what the second drew a frame before, and the second finds this frame's stamp and takes none. Read in the
// lab file (see the hook map, "What the sky and the haze keep between frames"); not yet seen in the game.
#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>

#include "decima/signatures.h"

namespace decima::haze {

inline constexpr Signature kBlend{"HazeBlend", "48 8B C4 53 56 57 41 54 41 55 41 56 41 57 48 81 EC 90 03 00 00 C5 F8 29 70 B8"};
// The state is the fog object of tiles::Fog; the context is the view's.
using Blend = void(void* state, void* gpu, const void* context, void* volume, void* light);

inline constexpr Signature kUpdateWeather{"Update fog and weather", "40 53 56 57 41 54 41 55 41 56 41 57 B8 10 1D 00 00"};
using UpdateWeather = void(void* state, void* gpu, const void* context, const void* constants);

struct WeatherStep {
    const void* renderer;
    const void* context;
    const void* state;
    const void* weather;
    std::uint32_t frame, context_frame;
    std::size_t slot;
    std::int32_t eye;
    float delta;
};
using WeatherPhase = std::array<float, 16>;
struct alignas(16) WeatherView { std::array<std::byte, 0x12D0> bytes; };

std::optional<WeatherStep> WeatherStepOf(const void* renderer, const void* context, const void* state,
                                         const std::uint32_t* frame) noexcept;
std::optional<WeatherPhase> WeatherPhaseOf(const void* state) noexcept;
bool SameWeatherFrame(const WeatherStep& first, const WeatherStep& second) noexcept;
bool CopyWithoutWeatherAdvance(const WeatherStep& step, WeatherView& copy) noexcept;

// Thread-local. A single confirmed first pass can qualify only its immediate sibling.
// Neither the view nor the phase read here is owned by the mod.
class WeatherPair {
public:
    void Forget() noexcept { first_.reset(); }
    void Advanced(const WeatherStep& step, WeatherPhase before, WeatherPhase after, unsigned epoch) noexcept;
    bool Share(const WeatherStep& step, const WeatherPhase& before, unsigned epoch,
               const std::uint32_t* frame, WeatherView& copy) noexcept;

private:
    struct First {
        WeatherStep step;
        WeatherPhase phase;
        unsigned epoch;
    };
    std::optional<First> first_;
};


// The stamp that leaves a state stamped `stamp` with no history in frame `frame`. Only a stamp of the frame before makes a
// history, and only that one is changed.
std::optional<std::uint32_t> StaleStamp(std::uint32_t stamp, std::uint32_t frame) noexcept;

// Where the game counts the frames that the blend compares with, in the executable at `game`. Null when it cannot be read.
const std::uint32_t* FrameCounter(const void* game) noexcept;

// Before the blend of the first eye of a pair: it takes no history, so none of the other eye's. True when the stamp changed.
bool ForgetOtherEye(void* state, const void* context, const std::uint32_t* frame) noexcept;

}  // namespace decima::haze
