#include "decima/render_settings_lease.h"

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <thread>

namespace {
using namespace decima;

const RenderSettings kOriginal{8, false, 0.5f, {0, 3}};
const RenderSettings kDuring{0, false, 1.0f, {0, 1}};

void Check(bool ok, const char* why) {
    if (ok) return;
    std::fprintf(stderr, "render settings lease: %s\n", why);
    std::exit(1);
}

struct Data {
    std::array<std::byte, 0xA00> renderer;
    std::array<std::uint8_t, 4> modes;

    Data() {
        renderer.fill(std::byte{0x53});
        modes = {0, 3, 17, 23};
        renderer[0x9C8] = std::byte{};
        Set(RenderSetting::Antialiasing, kOriginal);
        Set(RenderSetting::Scale, kOriginal);
    }

    void Set(RenderSetting field, const RenderSettings& settings) {
        switch (field) {
        case RenderSetting::Antialiasing:
            std::memcpy(renderer.data() + 0x90, &settings.antialiasing, sizeof settings.antialiasing);
            break;
        case RenderSetting::Scale:
            std::memcpy(renderer.data() + 0x5D4, &settings.scale, sizeof settings.scale);
            break;
        case RenderSetting::SecondViewMode:
            modes[1] = settings.modes[1];
            break;
        }
    }
};

struct Fixture {
    Data original, other;
    Data* current = &original;
    std::uint64_t lifetime = 1;
    bool no_read = false, no_write = false;
    unsigned fail_at = 0, change_at = 0, replace_at = 0, unreadable_after = 0, attempts = 0, writes = 0;
    std::array<RenderSetting, 32> fields{};
    RenderSettingsLease lease{RenderSettingsAccess{this, &Read, &Exchange}};

    std::optional<RenderSettingsSnapshot> Snapshot() const noexcept {
        if (no_read || !current) return {};
        const auto data = ReadRenderSettings(current->renderer.data(), current->modes.data());
        if (!data) return {};
        return RenderSettingsSnapshot{{current->renderer.data(), current->modes.data(), lifetime}, *data};
    }

    static std::optional<RenderSettingsSnapshot> Read(void* state) noexcept {
        return static_cast<Fixture*>(state)->Snapshot();
    }

    static RenderExchange Exchange(void* state, const RenderSettingsSnapshot& expected, RenderSetting field,
                                   const RenderSettings& next) noexcept {
        auto& self = *static_cast<Fixture*>(state);
        ++self.attempts;
        if (self.attempts == self.change_at) self.current->modes[0] = 2;
        if (self.attempts == self.replace_at) {
            self.current = &self.other;
            ++self.lifetime;
        }
        if (self.no_write || self.fail_at == self.attempts) return {false, RenderExchangeState::Unavailable};
        const auto actual = self.Snapshot();
        if (!actual) return {false, RenderExchangeState::Unavailable};
        if (actual->target != expected.target) return {false, RenderExchangeState::TargetChanged};
        if (*actual != expected) return {false, RenderExchangeState::Changed};
        self.current->Set(field, next);
        Check(self.writes < self.fields.size(), "bounded number of writes in a command");
        self.fields[self.writes++] = field;
        if (self.attempts == self.unreadable_after) {
            self.no_read = true;
            return {true, RenderExchangeState::Unavailable};
        }
        return {true, RenderExchangeState::Verified};
    }

    bool Begin() { return lease.Begin(*Snapshot(), 100, 300, true); }
};

void RestoreAtExpiry() {
    Fixture f;
    const Data before = f.original;
    Check(f.lease.State() == RenderLeaseState::Idle && f.lease.Tick(100, true) == RenderLeaseState::Idle && !f.writes,
          "idle does not write settings and requires explicit approval");
    Check(f.Begin() && f.lease.State() == RenderLeaseState::Active && f.Snapshot()->settings == kDuring,
          "approved preflight takes exactly the supervised render profile");
    auto desired = before;
    desired.Set(RenderSetting::Antialiasing, kDuring);
    desired.Set(RenderSetting::Scale, kDuring);
    desired.Set(RenderSetting::SecondViewMode, kDuring);
    Check(f.original.renderer == desired.renderer && f.original.modes == desired.modes && f.writes == 3,
          "no stores to DRS, the primary view, neighboring bytes or unrelated modes");
    Check(f.fields[2] == RenderSetting::SecondViewMode, "arm the second view after the renderer settings");
    Check(f.lease.Tick(299, true) == RenderLeaseState::Active && f.writes == 3, "matching fields need no repeated stores");
    Check(f.lease.Tick(300, true) == RenderLeaseState::Restored && f.writes == 6, "expire and restore at the deadline");
    Check(f.fields[3] == RenderSetting::SecondViewMode && f.original.renderer == before.renderer &&
          f.original.modes == before.modes, "restore second view first and return every byte to the baseline");
    Check(f.lease.Release() == RenderLeaseState::Restored && f.lease.Tick(400, true) == RenderLeaseState::Restored &&
          f.writes == 6, "cleanup is idempotent and context recovery does not rearm");
}

void Refuse() {
    Fixture f;
    auto permit = *f.Snapshot();
    Check(!f.lease.Begin(permit, 200, 200, true) && !f.lease.Begin(permit, 100, 300, false),
          "a stale permit or nonexploration context cannot start");
    f.original.renderer[0x9C8] = std::byte{1};
    Check(!f.Begin() && !f.lease.Begin(permit, 100, 300, true) && !f.writes, "do not normalize a DRS-on profile");
    f.original.renderer[0x9C8] = std::byte{};
    f.original.modes[1] = 1;
    Check(!f.Begin() && !f.writes, "don't claim an already altered profile");
    f.original.modes[1] = 3;
    ++f.lifetime;
    Check(!f.lease.Begin(permit, 100, 300, true) && !f.writes, "reuse of both addresses does not validate an old permit");
    Check(f.Begin() && !f.Begin() && f.lease.Tick(105, false) == RenderLeaseState::Restored && f.writes == 6,
          "reject competing activation and release on loss of context");
}

void PartialWrites() {
    for (const unsigned failed : {1U, 2U, 3U}) {
        Fixture f;
        f.fail_at = failed;
        Check(!f.Begin() && f.Snapshot()->settings == kOriginal && f.writes == (failed - 1) * 2,
              "acquisition failure rolls back the fields already changed");
    }
    Fixture f;
    f.unreadable_after = 1;
    Check(!f.Begin() && f.lease.State() == RenderLeaseState::RestorePending && f.writes == 1,
          "a failed verification retains the unfinished rollback");
    Check(f.lease.Release() == RenderLeaseState::RestorePending && f.writes == 1, "no writes without a valid snapshot");
    f.no_read = false;
    Check(f.lease.Release() == RenderLeaseState::Restored && f.Snapshot()->settings == kOriginal && f.writes == 2,
          "retry the owned field after observation becomes available");

    Check(f.Begin(), "start a clean lease after restoring the earlier one");
    f.fail_at = f.attempts + 2;
    Check(f.lease.Release() == RenderLeaseState::RestorePending && f.Snapshot()->settings.antialiasing == 8 &&
          f.Snapshot()->settings.scale == kDuring.scale && f.Snapshot()->settings.modes == kOriginal.modes,
          "continue restoring independent fields after an isolated failure");
    Check(!f.Begin() && f.lease.Tick(200, true) == RenderLeaseState::Restored && f.Snapshot()->settings == kOriginal,
          "retry cleanup without reacquiring the lease");

    Check(f.Begin(), "accept a second fresh preflight");
    f.unreadable_after = f.attempts + 3;
    Check(f.lease.Release() == RenderLeaseState::RestorePending, "do not claim restoration without a final read");
    const auto restored_writes = f.writes;
    f.no_read = false;
    Check(f.lease.Release() == RenderLeaseState::Restored && f.writes == restored_writes,
          "retry confirmation without repeating completed stores");
}

void ExternalChange() {
    Fixture f;
    Check(f.Begin(), "fixture acquired settings");
    auto other = kOriginal;
    other.antialiasing = 7;
    f.original.Set(RenderSetting::Antialiasing, other);
    f.original.modes[0] = 2;
    f.original.renderer[0x9C8] = std::byte{1};
    Check(f.lease.Tick(110, true) == RenderLeaseState::OwnershipLost && f.writes == 5,
          "an external field change cancels the lease and restores only the fields still owned");
    Check(f.Snapshot()->settings == RenderSettings{7, true, 0.5f, {2, 3}}, "leave external writes untouched");
    Check(f.lease.Release() == RenderLeaseState::OwnershipLost && f.writes == 5, "never seize a dropped field again");

    Fixture race;
    race.change_at = 2;
    Check(!race.Begin() && race.lease.State() == RenderLeaseState::OwnershipLost && race.writes == 2 &&
          race.Snapshot()->settings == RenderSettings{8, false, 0.5f, {2, 3}}, "compare the complete snapshot inside the write");

    Fixture changed;
    changed.replace_at = 2;
    Check(!changed.Begin() && changed.lease.State() == RenderLeaseState::TargetLost && changed.writes == 1 &&
          changed.Snapshot()->settings == kOriginal && changed.lease.Release() == RenderLeaseState::TargetLost,
          "abandon vanished targets without touching either allocation during cleanup");

    Fixture replaced_during_restore;
    Check(replaced_during_restore.Begin(), "fixture acquired the target before cleanup");
    replaced_during_restore.replace_at = replaced_during_restore.attempts + 2;
    Check(replaced_during_restore.lease.Release() == RenderLeaseState::TargetLost && replaced_during_restore.writes == 4 &&
          replaced_during_restore.Snapshot()->settings == kOriginal, "abort remaining stores when the target changes during cleanup");

    Fixture reused;
    Check(reused.Begin(), "fixture acquired the old target");
    ++reused.lifetime;
    Check(reused.lease.Tick(110, true) == RenderLeaseState::TargetLost && reused.writes == 3 &&
          reused.lease.Release() == RenderLeaseState::TargetLost,
          "a recycled target at the same addresses is never restored as the earlier owner");
}

// A cut of a scene: the game lays its views out again and writes what it had before the pair.
void WrittenBack() {
    Fixture f;
    Check(f.Begin(), "fixture acquired settings");
    f.original.Set(RenderSetting::SecondViewMode, kOriginal);
    Check(f.lease.Tick(110, true) == RenderLeaseState::Active && f.writes == 4 && f.Snapshot()->settings == kDuring,
          "the game's own value of before is taken again, with one store");
    f.original.Set(RenderSetting::Antialiasing, kOriginal);
    f.original.Set(RenderSetting::Scale, kOriginal);
    f.original.Set(RenderSetting::SecondViewMode, kOriginal);
    Check(f.lease.Tick(120, true) == RenderLeaseState::Active && f.writes == 7 && f.Snapshot()->settings == kDuring, "also all of them at once");
    Check(f.lease.Release() == RenderLeaseState::Restored && f.Snapshot()->settings == kOriginal, "and at the end the game has its own");

    Fixture mixed;
    Check(mixed.Begin(), "fixture acquired settings");
    mixed.original.Set(RenderSetting::Scale, kOriginal);
    mixed.original.modes = {2, 0, 17, 23};
    Check(mixed.lease.Tick(110, true) == RenderLeaseState::OwnershipLost && mixed.Snapshot()->settings == RenderSettings{8, false, 0.5f, {2, 0}},
          "a view of another kind is the game's, and nothing is taken for the rest");

    Fixture chosen;
    Check(chosen.Begin(), "fixture acquired settings");
    chosen.original.Set(RenderSetting::Scale, {8, false, 0.7f, {0, 3}});
    chosen.original.Set(RenderSetting::SecondViewMode, kOriginal);
    Check(chosen.lease.Tick(110, true) == RenderLeaseState::OwnershipLost && chosen.Snapshot()->settings == RenderSettings{8, false, 0.7f, {0, 3}},
          "a new value of the game's in a field of ours stays the game's");

    Fixture refused;
    Check(refused.Begin(), "fixture acquired settings");
    refused.original.Set(RenderSetting::SecondViewMode, kOriginal);
    refused.fail_at = refused.attempts + 1;
    Check(refused.lease.Tick(110, true) == RenderLeaseState::OwnershipLost && refused.Snapshot()->settings == kOriginal,
          "a store that fails gives everything back");

    Fixture replaced;
    Check(replaced.Begin(), "fixture acquired settings");
    replaced.original.Set(RenderSetting::SecondViewMode, kOriginal);
    replaced.replace_at = replaced.attempts + 1;
    Check(replaced.lease.Tick(110, true) == RenderLeaseState::TargetLost && replaced.writes == 3 && replaced.Snapshot()->settings == kOriginal,
          "and a renderer that is gone gets nothing");
}

void AnotherScale() {
    const auto begin = [](Fixture& f, float scale) { return f.lease.Begin(*f.Snapshot(), 100, 300, true, true, scale); };
    Fixture f;
    Check(f.lease.Rescale(0.8f) == RenderLeaseState::Idle && !f.writes, "nothing to change before a pair");
    Check(begin(f, 0.8f), "a pair in DLSS");
    const auto writes = f.writes;
    Check(f.lease.Rescale(0.8f) == RenderLeaseState::Active && f.writes == writes, "the same size is not written again");
    Check(f.lease.Rescale(0.9f) == RenderLeaseState::Active && f.writes == writes + 1 && f.Snapshot()->settings.scale == 0.9f &&
          f.lease.Tick(110, true) == RenderLeaseState::Active, "another size is one write, and the lease goes on with it");
    Check(f.lease.Rescale(0.4f) == RenderLeaseState::Active && f.lease.Rescale(1.1f) == RenderLeaseState::Active &&
          f.Snapshot()->settings.scale == 0.9f, "a size that DLSS cannot take is left alone");
    Check(f.lease.Release() == RenderLeaseState::Restored && f.Snapshot()->settings == kOriginal, "the game's own scale comes back");

    Fixture same;
    Check(begin(same, kOriginal.scale) && same.lease.Rescale(0.7f) == RenderLeaseState::Active &&
          same.lease.Release() == RenderLeaseState::Restored && same.Snapshot()->settings == kOriginal,
          "also when the pair began at the game's own");

    Fixture plain;
    Check(plain.Begin() && plain.lease.Rescale(0.8f) == RenderLeaseState::Active && plain.Snapshot()->settings == kDuring, "a pair without DLSS keeps its size");

    Fixture taken;
    Check(begin(taken, 0.8f), "a pair in DLSS");
    auto other = kOriginal;
    other.scale = 0.6f;
    taken.original.Set(RenderSetting::Scale, other);
    Check(taken.lease.Rescale(0.9f) != RenderLeaseState::Active && taken.Snapshot()->settings.scale == 0.6f, "what somebody else wrote stays, and the pair ends");
}

void ConcurrentBegin() {
    Fixture f;
    const auto permit = *f.Snapshot();
    bool first = false, second = false;
    std::thread a([&] { first = f.lease.Begin(permit, 100, 300, true); });
    std::thread b([&] { second = f.lease.Begin(permit, 100, 300, true); });
    a.join();
    b.join();
    Check(first != second && f.writes == 3 && f.lease.Release() == RenderLeaseState::Restored, "one caller owns the render settings");
}

}  // namespace

int main() {
    RestoreAtExpiry();
    Refuse();
    PartialWrites();
    ExternalChange();
    WrittenBack();
    AnotherScale();
    ConcurrentBegin();
}
