// SPDX-License-Identifier: GPL-3.0-only
#include "decima/water_surface.h"

#include <array>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <limits>
#include <thread>
#include <vector>

namespace {
using namespace decima;
using water::Surface;
using water::Reason;

void Check(bool good, const char* reason) {
    if (!good) {
        std::fprintf(stderr, "water surface: %s\n", reason);
        std::exit(1);
    }
}

template<class T>
void Put(std::byte* to, std::size_t at, T value) { std::memcpy(to+at, &value, sizeof value); }

struct Frame {
    std::vector<std::byte> owner = std::vector<std::byte>(0xA410 + 0xCB0);
    std::array<std::byte, 0x330> task{};
    std::byte* record = owner.data();
    std::byte* lens = record + 0x20;
    EyeSourceSet source{1, 1, record, 1, 0};
    ViewFrustum centre{};
    std::array<core::Frustum, 2> fields{
        core::Frustum{-1.37638194f, .96568874f, -1.42814798f, 1.42814798f},
        core::Frustum{-.96568874f, 1.37638194f, -1.42814798f, 1.42814798f}};
    Frame() {
        Put(task.data(), 0x328, &source);
        Put(record, 0, 125572u);
        Put(record, 0x898, 1);
        Put(record, 0x988, record + 0xA410);
        Put(lens, 0x00, std::array{2444.3972214385867, 898.4114806354046, 111.3904186915958});
        Put(lens, 0x18, std::array{1.f, 0.f, 0.f});
        Put(lens, 0x24, std::array{0.f, .8660254f, .5f});
        Put(lens, 0x30, std::array{0.f, -.5f, .8660254f});
        Put(lens, 0x40, std::array{.2f, 10000.f, .0831838772f, -.0831838772f, -.14788245f, .14788245f});
        const auto c = ReadProducedCamera(record);
        Check(c.has_value(), "fixture is a native record");
        centre = c->camera.frustum;
    }
    void Track(float ipd = .063f) { water::Track(record, centre, fields, ipd); }
};

std::array<float, 4> Bounds(const void* frustum) {
    std::array<float, 4> extents;
    std::memcpy(extents.data(), static_cast<const std::byte*>(frustum) + 0x48, sizeof extents);
    return extents;
}

void TwoSelectors() {
    Frame f;
    const auto original = f.owner;
    f.Track();
    Check(Surface::Frustum(f.lens) == f.lens, "unrelated native callers stay untouched");
    {
        Surface task(f.task.data());
        const auto* first = Surface::Frustum(f.lens);
        Check(first != f.lens, "coarse surface culling must receive the tracked aperture");
        const auto* second = Surface::Frustum(f.lens);
        Check(first == second && task.applied() == 2, "fine wavefronts share the same immutable frustum");
        auto e = Bounds(first);
        Check(e[0] == .2f * f.fields[0].up && e[1] == .2f * f.fields[0].down &&
              e[2] == .2f * f.fields[0].left - .0315f && e[3] == .2f * f.fields[1].right + .0315f,
              "both eyes covered at the native near plane");
        Check(std::memcmp(first, f.lens, 0x48) == 0 &&
              std::memcmp(static_cast<const std::byte*>(first) + 0x58, f.lens + 0x58, 8) == 0,
              "no changes to pose, depth range or projection mode");
        // 084 and 085: the receiving surface at 104.44 m sits below a camera at 111.39 m.
        const double delta = std::atan2(111.39 - 104.44, 160.) + .5235987756;
        const double q = -.2 * std::tan(delta);
        Check(q < Bounds(f.lens)[1] && q > e[1], "the exposed bed is below the old selector but inside the eye field");
        Check(Surface::Frustum(f.lens + 16) == f.lens + 16 && task.other() == 1, "a distinct camera is not the primary camera");
        {
            Surface nested(nullptr);
            Check(Surface::Frustum(f.lens) == f.lens, "a nested unrelated task cannot see the outer lens");
        }
        std::thread worker([&] {
            Check(Surface::Frustum(f.lens) == f.lens, "a worker cannot inherit another worker's lens");
            Surface concurrent(f.task.data());
            const auto* local = Surface::Frustum(f.lens);
            Check(local != first && local != f.lens && Bounds(local) == e, "concurrent private storage");
        });
        worker.join();
        Check(Surface::Frustum(f.lens) == first && task.applied() == 3, "outer task resumes after nesting");
    }
    Check(f.owner == original && Surface::Frustum(f.lens) == f.lens, "no native state or escaped override");
    water::Reset();
}

void DelayedWorker() {
    Frame a, b, c;
    Put(b.record, 0, 125573u);
    Put(c.record, 0, 125574u);
    b.fields[1].right = 1.6f;
    a.Track();
    b.Track();
    {
        Surface task(a.task.data());
        Check(task.reason() == Reason::Matched && Bounds(Surface::Frustum(a.lens))[3] == .2f * a.fields[1].right + .0315f,
              "a queued worker still covers its own eyes after the next camera starts");
    }
    c.Track();
    Check(Surface(a.task.data()).reason() == Reason::Record, "an old camera expires even when the address stays live");
    Put(b.record, 0, 125575u);
    Check(Surface(b.task.data()).reason() == Reason::Stamp, "a reused record still needs its exact frame");
    Put(b.record, 0, 125573u);
    Put(a.record, 0, 125576u);
    a.Track();
    Check(Surface(c.task.data()).reason() == Reason::Record, "do not bridge a frame gap");
    Put(c.record, 0, 125577u);
    c.Track();
    Check(Surface(a.task.data()).reason() == Reason::Matched, "the next consecutive camera is eligible again");
    water::Reset();
    Check(Surface(a.task.data()).reason() == Reason::Untracked, "the preceding camera is also forgotten");
    Check(Surface(c.task.data()).reason() == Reason::Untracked, "no previous view survives a reset");
}

void Rejects() {
    Frame f;
    const auto check = [&](const void* owner, Reason expected) {
        Surface probe(owner);
        Check(probe.reason() == expected && Surface::Frustum(f.lens) == f.lens && !probe.applied(), "unchanged if any evidence fails");
    };
    water::Reset();
    check(f.task.data(), Reason::Untracked);
    f.Track();
    check(nullptr, Reason::Source);
    check(reinterpret_cast<void*>(std::numeric_limits<std::uintptr_t>::max() - 3), Reason::Source);
    f.source.count = 2;
    check(f.task.data(), Reason::Source);
    f.source.count = 1;
    f.source.flags = 2;
    check(f.task.data(), Reason::Source);
    f.source.flags = 1;
    f.source.records = f.lens;
    check(f.task.data(), Reason::Record);
    f.source.records = f.record;
    Put(f.record, 0, 125573u);
    check(f.task.data(), Reason::Stamp);
    Put(f.record, 0, 125572u);
    Put(f.record, 0x89C, 1);
    check(f.task.data(), Reason::Camera);
    Put(f.record, 0x89C, 0);
    Put(f.record, 0x988, f.record);
    check(f.task.data(), Reason::Camera);
    Put(f.record, 0x988, f.record + 0xA410);
    Put(f.lens, 0x40, .15f);
    check(f.task.data(), Reason::Camera);
    Put(f.lens, 0x40, .2f);
    f.Track(.25f);
    check(f.task.data(), Reason::Untracked);
    const auto valid = f.centre;
    f.centre.far_plane = std::numeric_limits<float>::infinity();
    Put(f.lens, 0x44, f.centre.far_plane);
    f.Track();
    check(f.task.data(), Reason::Untracked);
    f.centre = valid;
    Put(f.lens, 0x44, valid.far_plane);
    f.centre.position[0] = std::numeric_limits<double>::infinity();
    Put(f.lens, 0, f.centre.position);
    f.Track();
    check(f.task.data(), Reason::Untracked);
    f.centre = valid;
    Put(f.lens, 0, valid.position);
    f.Track(0.f);
    {
        Surface task(f.task.data());
        const auto span = Bounds(Surface::Frustum(f.lens));
        Check(span[2] == .2f * f.fields[0].left && span[3] == .2f * f.fields[1].right, "zero diagnostic has no artificial IPD");
    }
    f.fields.fill({-.3f, .3f, -.25f, .25f});
    f.Track(0.f);
    check(f.task.data(), Reason::Covered);
    f.fields[0].down = std::numeric_limits<float>::quiet_NaN();
    f.Track();
    check(f.task.data(), Reason::Untracked);
    water::Reset();
}
}  // namespace

int main() {
    TwoSelectors();
    DelayedWorker();
    Rejects();
}
