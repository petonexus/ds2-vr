#include "decima/fsr_input.h"

#include <cstring>

#include "decima/memory.h"

namespace decima::fsr {

bool NativeTrial() noexcept {
    const auto test = simulator.load();
    return selection.route() == Route::Development && test && test();
}

Inputs Decode(const dlss::Arguments& arguments) noexcept {
    Inputs inputs{};
    const auto get = [&](std::size_t at, auto& value) {
        std::memcpy(&value, arguments.bytes.data() + at, sizeof value);
    };
    get(0, inputs.drawn);
    get(0x10, inputs.jitter);
    get(0x18, inputs.motion);
    get(0x20, inputs.seconds);
    get(0x24, inputs.planes);
    get(0x2C, inputs.fov);
    get(0x30, inputs.metres);
    get(0x34, inputs.sharpness);
    get(0x38, inputs.flags);
    get(0x88, inputs.exposure.resource);
    get(0x90, inputs.exposure.state);
    get(0xA8, inputs.composition.resource);
    get(0xB0, inputs.composition.state);
    return inputs;
}

bool Available(const void* upscaler) noexcept {
    std::uint8_t flag = 0;
    return upscaler && ReadMemory(reinterpret_cast<std::uintptr_t>(upscaler) + 0xB, flag) && flag == 1;
}

std::optional<Frame> LocalFrame(const Inputs& inputs, const dlss::Constants& original, dlss::Size drawn, dlss::Size shown,
                                const sky::Stereo& camera, std::uint64_t draw, std::uint64_t generation, bool restart) noexcept {
    sky::VectorScale scale{}, jitter{};
    std::memcpy(scale.data(), original.bytes.data() + 0x148, sizeof(scale));
    std::memcpy(jitter.data(), original.bytes.data() + 0x140, sizeof(jitter));
    // The engine reports the allocation size even for a smaller render. Only accept the measured convention.
    if (inputs.drawn != shown || scale != sky::kLeftScale || inputs.motion != scale || inputs.jitter != jitter ||
        inputs.flags[0] > 1 || inputs.flags != std::array<std::uint8_t, 8>{inputs.flags[0], 1, 1, 0, 0, 0, 0, 0}) return {};
    const sky::VectorScale pixels{scale[0] * static_cast<float>(drawn.width), scale[1] * static_cast<float>(drawn.height)};
    return Frame{draw, generation, camera, drawn, shown, jitter, pixels, true, true, true,
                 restart || inputs.flags[0] || original.bytes[0x19B] != std::byte{0}};
}

}  // namespace decima::fsr
