#include "ds2/arms_log.h"

#include <algorithm>
#include <cmath>

#include "core/json.h"
#include "ds2/hand_cargo.h"
#include "ds2/issues.h"
#include "ds2/one_eye.h"
#include "ds2/pair_load.h"

namespace ds2 {

namespace {

std::string Millimetres(core::Vec3 at) {
    const auto text = [](float metres) { return std::to_string(std::isfinite(metres) ? std::lround(std::clamp(metres, -100.f, 100.f) * 1000) : 0L); };
    return "[" + text(at.x) + "," + text(at.y) + "," + text(at.z) + "]";
}

}  // namespace

void ArmsLog::Note(const Pose& pose) {
    const std::lock_guard lock(lock_);
    last_[count_++ % kPoses] = pose;
}

std::string ArmsLog::Json() const {
    std::array<Pose, kPoses> last;
    std::uint64_t count = 0;
    {
        const std::lock_guard lock(lock_);
        last = last_, count = count_;
    }
    // A pose sampled before consent may have arrived after it. Drop the whole boundary tick.
    const auto after = PlayerIssues().poses_after.load();
    if (after && count && last[(count - 1) % kPoses].tick <= after) count = 0;
    const auto newest = count ? last[(count - 1) % kPoses] : Pose{};
    std::string rows = "[";
    for (auto i = count - std::min<std::uint64_t>(count, kPoses); i < count; ++i) {
        const auto& pose = last[i % kPoses];
        if (after && pose.tick <= after) continue;
        rows += (rows.size() > 1 ? ",[" : "[") + std::to_string(newest.tick - pose.tick) + "," + std::to_string(newest.pair - pose.pair) + "," +
                (pose.single ? "1" : "0") + "," + Millimetres(pose.base);
        for (const auto& glove : pose.gloves) rows += "," + (glove ? Millimetres(*glove) : std::string("null"));
        rows += "]";
    }
    return core::Json().Add("last", newest.tick).Add("pair", newest.pair).Raw("poses", rows + "]").Text();
}

ArmsLog& GameArmsLog() {
    static ArmsLog log;
    return log;
}

void NoteArms(std::uint64_t now, const HandsNow& hands) {
    if (!hands.room) return;
    constexpr core::Vec3 kBefore{0, 0, -.4f};  // so that a turn of the base shows as well, as far as a hand is held out
    GameArmsLog().Note({now, GamePairLoad().Last().number, one_eye::Single(0), hands.room->position + core::Rotate(hands.room->orientation, kBefore),
                        hands.glove_knuckles});
}

}  // namespace ds2
