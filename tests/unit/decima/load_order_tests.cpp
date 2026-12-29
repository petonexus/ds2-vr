// What makes two readings of his load the same one (issue 158): the back may be in another order and nothing else may differ.
#include "decima/load_order.h"

#include <cstdio>
#include <cstdlib>
#include <initializer_list>

namespace {

void Check(bool ok, const char* why) {
    if (ok) return;
    std::fprintf(stderr, "load order: %s\n", why);
    std::exit(1);
}

decima::SlotPieces Slot(std::initializer_list<std::uint64_t> ids, std::uint16_t units) {
    decima::SlotPieces slot;
    for (const auto id : ids) slot.ids[slot.count++] = id;
    slot.units = units;
    return slot;
}

}  // namespace

int main() {
    decima::CarriedLoad before;
    before.back = Slot({11, 12, 13, 14}, 9);
    before.others[0] = Slot({21, 22}, 2);
    before.others[3] = Slot({31}, 1);
    Check(before.SamePieces(before), "a load is the same as itself");
    Check(decima::CarriedLoad{}.SamePieces({}), "and so is an empty one");

    auto after = before;
    after.back = Slot({14, 11, 13, 12}, 9);
    Check(after.SamePieces(before), "another order on the back keeps every piece");
    after.back = Slot({14, 11, 13}, 9);
    Check(!after.SamePieces(before), "a lost piece");
    after.back = Slot({14, 11, 13, 13}, 9);
    Check(!after.SamePieces(before), "a piece twice in the place of another");
    after.back = Slot({14, 11, 13, 12}, 8);
    Check(!after.SamePieces(before), "a pack of another size");

    after = before;
    after.others[0] = Slot({22, 21}, 2);
    Check(!after.SamePieces(before), "what hangs on an arm stays as it hangs");
    after = before;
    after.others[3] = Slot({}, 0);
    after.back = Slot({11, 12, 13, 14, 31}, 10);
    Check(!after.SamePieces(before), "a piece of the waist may not go to the back");
}
