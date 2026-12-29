#include "ds2/hand_cargo.h"

#include <cstdio>
#include <cstdlib>

namespace {
void Check(bool ok, const char* reason) {
    if (!ok) {
        std::fprintf(stderr, "stow confirmation: %s\n", reason);
        std::exit(1);
    }
}
}  // namespace

int main() {
    constexpr std::uint64_t id = (1ull << 60) + 42, other = id + 1;
    ds2::StowConfirmation pending{100, id};
    using Result = ds2::StowConfirmation::Result;
    decima::CargoInventory actual;
    actual.right.ids[0] = id;
    actual.right.count = 1;
    Check(pending.Verify(110, {}) == Result::Waiting, "no proof from an unreadable inventory");
    Check(pending.Verify(120, actual) == Result::Waiting, "queued stow still in the hand");
    actual.back.ids[0] = id;
    actual.back.count = 1;
    Check(pending.Verify(130, actual) == Result::Waiting, "a transient duplicate cannot confirm arrival");
    actual.right.count = 0;
    actual.back.ids[0] = other;
    Check(pending.Verify(140, actual) == Result::Waiting, "any other piece cannot confirm the transfer");
    actual.back.ids[0] = id;
    Check(pending.Verify(150, actual) == Result::Arrived, "that same piece on the back and absent in both hands");
    Check(pending.Verify(99, actual) == Result::Expired, "no future receipt");
    Check(pending.Verify(3101, actual) == Result::Expired, "a later unrelated transfer cannot count");
    return 0;
}
