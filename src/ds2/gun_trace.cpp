#include "ds2/gun_trace.h"

#include <algorithm>
#include <cmath>
#include <cstdio>

#include "core/gun_hand.h"
#include "core/json.h"

namespace ds2 {
namespace {

bool Unit(core::Quat q) { return std::abs(q.x * q.x + q.y * q.y + q.z * q.z + q.w * q.w - 1) < .001f; }

bool Valid(const core::Pose& pose) { return Unit(pose.orientation) && std::isfinite(core::Length(pose.position)); }

bool Valid(const core::Frustum& f) {
    return f.left < f.right && f.down < f.up && std::isfinite(f.right - f.left) && std::isfinite(f.up - f.down);
}

std::string Triple(double x, double y, double z) {
    char text[96];
    std::snprintf(text, sizeof text, "[%.17g,%.17g,%.17g]", x, y, z);
    return text;
}

std::string XYZ(core::Vec3 v) { return Triple(v.x, v.y, v.z); }

std::string Pose(const core::Pose& p) {
    const auto q = p.orientation;
    return core::Json().Raw("p", XYZ(p.position)).Raw("q_xyz", Triple(q.x, q.y, q.z)).Add("q_w", q.w).Text();
}

std::string Eye(const core::Pose& p, const core::Frustum& f) {
    return core::Json().Raw("pose", Pose(p)).Add("l", f.left).Add("r", f.right).Add("d", f.down).Add("u", f.up).Text();
}

std::string Marker(const SightView& view) {
    const auto& source = view.muzzle;
    const auto barrel = source ? core::Json().Add("input", source->input).Add("sampled", source->sampled)
        .Add("id", source->id).Add("supported", source->supported).Add("used", source->used).Raw("origin", XYZ(source->line.origin))
        .Raw("axis", XYZ(source->line.forward)).Text() : std::string("null");
    return core::Json().Add("tick", view.tick).Add("serial", view.serial).Raw("grip", Pose(view.grip)).Raw("point", XYZ(view.point))
        .Raw("left", Eye(view.eyes.left, view.fields[0])).Raw("right", Eye(view.eyes.right, view.fields[1]))
        .Raw("muzzle", barrel).Text();
}

}  // namespace

GunTrace& TracedShots() {
    static GunTrace trace;
    return trace;
}

void GunTrace::Start(std::uint64_t now) {
    const std::lock_guard guard(lock_);
    recent_ = {};
    submitted_ = {};
    busy_ = 0;
    count_ = views_ = rejected_ = 0;
    from_ = now;
    until_ = now ? now + 45'000 : 0;
}

void GunTrace::Stop() { Start(0); }

void GunTrace::Submitted(const SightView& view) {
    if (!Active(view.tick) || !view.serial || !Valid(view.grip) || !Valid(view.eyes.left) || !Valid(view.eyes.right) ||
        !Valid(view.fields[0]) || !Valid(view.fields[1]) || !std::isfinite(core::Length(view.point))) return;
    const std::unique_lock guard(lock_, std::try_to_lock);
    if (!guard) { ++busy_; return; }
    if (!Active(view.tick) || view.tick < from_) return;
    const auto prior = std::find_if(submitted_.begin(), submitted_.end(), [&](const Receipt& r) { return r.view.tick == view.tick; });
    auto& receipt = prior == submitted_.end() ? submitted_[views_++ % submitted_.size()] : *prior;
    if (prior == submitted_.end()) receipt = {view};
    else if (receipt.view.serial != view.serial) receipt.ambiguous = true;
    // xrEndFrame may return after a projectile using this input was described.
    for (auto& shot : recent_) if (shot.input == view.tick) shot.receipt = receipt;
}

void GunTrace::Fired(std::uint64_t now, std::uint64_t number, const GunGrip& grip, const decima::BodyFrame& body,
                     const decima::Reticle& reticle, const decima::Bullet& bullet) {
    if (!Active(now)) return;
    const auto rotation = core::Conjugate(grip.model.orientation);
    const auto in_grip = [&](const auto& p) { return core::Rotate(rotation, body.Point(p) - grip.model.position); };
    const auto& v = bullet.velocity;
    const auto velocity = core::Rotate(rotation, body.Direction({v[0], v[1], v[2]}));
    const auto start = in_grip(bullet.start);
    const auto speed = core::Length(velocity);
    const std::unique_lock guard(lock_, std::try_to_lock);
    if (!guard) { ++busy_; return; }
    if (!Active(now) || now < from_) return;
    if (!grip.tick || grip.tick < from_ || grip.tick > now || now - grip.tick > core::kGunHandFreshMs || !grip.gun.weapon ||
        !grip.gun.id || grip.gun.id != reticle.owner.id || grip.gun.weapon != reticle.owner.weapon || !Valid(grip.model) ||
        !std::isfinite(core::Length(start)) || !std::isfinite(speed) || speed <= 0) {
        ++rejected_;
        return;
    }
    auto& shot = recent_[count_++ % recent_.size()];
    shot = {now, number, grip.tick, grip.gun.id, grip.supported, bullet, start, velocity};
    if (reticle.point) {
        const auto point = in_grip(*reticle.point);
        if (std::isfinite(core::Length(point))) shot.camera = point;
    }
    for (const auto& receipt : submitted_) if (receipt.view.tick == grip.tick) shot.receipt = receipt;
}

std::string GunTrace::Describe(const Record& shot) {
    const auto& p = shot.bullet.start;
    const auto& v = shot.bullet.velocity;
    const bool ambiguous = shot.receipt && shot.receipt->ambiguous;
    return core::Json().Add("tick", shot.tick).Add("number", shot.number).Add("input", shot.input)
        .Add("id", shot.id).Add("supported", shot.supported)
        .Raw("start_world", Triple(p[0], p[1], p[2])).Raw("velocity_world", Triple(v[0], v[1], v[2]))
        .Raw("start_grip", XYZ(shot.start)).Raw("velocity_grip", XYZ(shot.velocity))
        .Raw("camera_grip", shot.camera ? XYZ(*shot.camera) : "null")
        .Add("ambiguous", ambiguous).Raw("sight", shot.receipt && !ambiguous ? Marker(shot.receipt->view) : "null").Text();
}

std::string GunTrace::Read(std::uint64_t now) const {
    decltype(recent_) snapshot;
    std::uint64_t count = 0, from = 0, views = 0, rejected = 0;
    bool active = false;
    {
        const std::lock_guard guard(lock_);
        count = count_;
        snapshot = recent_;
        from = from_;
        views = views_;
        rejected = rejected_;
        active = Active(now);
    }
    std::string rows = "[";
    const auto first = count > snapshot.size() ? count - snapshot.size() : 0;
    for (auto i = first; i < count; ++i) {
        if (i != first) rows += ',';
        rows += Describe(snapshot[i % snapshot.size()]);
    }
    return core::Json().Add("ok", true).Add("active", active).Add("from", from).Add("count", count)
        .Add("views", views).Add("rejected", rejected).Add("busy", busy_.load()).Raw("records", rows + "]").Text();
}

}  // namespace ds2
