// Short, explicitly armed diagnostic. The marker receipt and the model pose must come from the same XR sample.
#pragma once

#include <array>
#include <atomic>
#include <cstdint>
#include <mutex>
#include <optional>
#include <string>

#include "core/eyes.h"
#include "core/projection.h"
#include "decima/arm_pose.h"
#include "decima/gun_aim.h"
#include "ds2/muzzle_view.h"

namespace ds2 {

struct SightView {
    std::uint64_t tick = 0, serial = 0;
    core::Pose grip{};  // tracking space
    core::Vec3 point{};
    core::EyePair eyes{};
    std::array<core::Frustum, 2> fields{};
    std::optional<MuzzleReading> muzzle{};
};

class GunTrace {
public:
    void Start(std::uint64_t now);
    void Stop();
    bool Active(std::uint64_t now) const { return now && now < until_.load(std::memory_order_relaxed); }
    void Submitted(const SightView& view);
    void Fired(std::uint64_t now, std::uint64_t number, const GunGrip& grip, const decima::BodyFrame& body,
               const decima::Reticle& reticle, const decima::Bullet& bullet);
    std::string Read(std::uint64_t now) const;

private:
    struct Receipt {
        SightView view{};
        bool ambiguous = false;
    };
    struct Record {
        std::uint64_t tick = 0, number = 0, input = 0;
        unsigned id = 0;
        bool supported = false;
        decima::Bullet bullet{};
        core::Vec3 start{}, velocity{};
        std::optional<core::Vec3> camera{};
        std::optional<Receipt> receipt{};
    };
    static std::string Describe(const Record& shot);
    std::atomic<std::uint64_t> until_ = 0;
    mutable std::mutex lock_;
    std::uint64_t from_ = 0, count_ = 0, views_ = 0, rejected_ = 0;
    std::atomic<unsigned> busy_ = 0;
    std::array<Record, 12> recent_{};
    std::array<Receipt, 24> submitted_{};
};

GunTrace& TracedShots();

}  // namespace ds2
