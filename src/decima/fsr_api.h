// Only the upscaler calls and descriptor shapes used by DS2 1.10.89.0. See the hook map.
#pragma once

#include <cstddef>
#include <cstdint>

#include "decima/fsr_input.h"
#include "decima/fsr_pair.h"

namespace decima::fsr {

struct Backend {
    std::uint64_t type = 2;
    const void* next = nullptr;
    void* device;
};

struct CreateInfo {
    std::uint64_t type = 0x10000;
    const Backend* backend;
    std::uint32_t flags;
    dlss::Size maximum, shown;
    std::uint32_t pad = 0;
    void* message = nullptr;
};
static_assert(sizeof(CreateInfo) == 0x30 && offsetof(CreateInfo, maximum) == 0x14);

struct Surface {
    void* texture;
    std::uint32_t kind, format, width, height, depth, levels, flags, usage, state, pad;
};
static_assert(sizeof(Surface) == 0x30 && offsetof(Surface, state) == 0x28);

struct SubmitInfo {
    std::uint64_t type = 0x10001;
    const void* next = nullptr;
    void* commands;
    Surface colour, depth, motion, exposure, reactive, composition, output;
    std::array<float, 2> jitter, scale;
    dlss::Size drawn, shown;
    std::uint32_t sharpen;
    float sharpness, milliseconds, exposure_scale;
    std::uint32_t reset;
    float near_value, far_value, fov, metres;
    std::uint32_t flags;
};
static_assert(sizeof(SubmitInfo) == 0x1B0 && offsetof(SubmitInfo, jitter) == 0x168 && offsetof(SubmitInfo, reset) == 0x198);

struct Pictures {
    dlss::Picture colour, depth, motion, exposure, reactive, composition, output;
};

struct Api {
    using Create = std::uint32_t(void**, const CreateInfo*, const void*);
    using Destroy = std::uint32_t(void**, const void*);
    using Submit = std::uint32_t(void**, const SubmitInfo*);
    Create* create;
    Destroy* destroy;
    Submit* submit;
};

// The two handles are never shared with the game. Close only after the GPU has retired the last pair.
class Contexts {
public:
    Contexts() = default;
    Contexts(const Contexts&) = delete;
    Contexts& operator=(const Contexts&) = delete;
    bool Open(std::size_t side, const Api& api, const void* allocator, const CreateInfo& settings) noexcept;
    std::uint32_t Submit(std::size_t side, const SubmitInfo& info) noexcept;
    bool Close() noexcept;
    bool ready() const noexcept { return handles_[0] && handles_[1] && handles_[0] != handles_[1]; }

private:
    Api api_{};
    const void* allocator_ = nullptr;
    std::array<void*, 2> handles_{};
};

Api LoadedApi() noexcept;
const void* Allocator(const void* upscaler) noexcept;
std::optional<CreateInfo> Settings(const Inputs& inputs, const Eye& eye, const Backend& backend) noexcept;
std::optional<SubmitInfo> Describe(const Inputs& inputs, const Eye& eye, bool reset, void* commands, const Pictures& pictures) noexcept;

}  // namespace decima::fsr
