// The pieces of cargo on both sides of a move and everywhere else on him, by their numbers. A box that goes between his hand and a
// vehicle must leave one side, arrive on the other, and change nothing besides.
#pragma once

#include <algorithm>
#include <cstdint>
#include <vector>

namespace core {

struct LoadCount {
    std::vector<std::uint64_t> vehicle, hand, others;  // `others` is his back, his arms, his waist and his other hand
};

// The game lays a load out anew after each move, so the order means nothing. A number that is there twice is a doubled piece, and
// makes the two unequal.
inline bool SamePieces(std::vector<std::uint64_t> a, std::vector<std::uint64_t> b) {
    std::ranges::sort(a);
    std::ranges::sort(b);
    return a == b;
}

// Whether this piece alone has gone from his hand onto the vehicle, or the other way.
inline bool OnlyMoved(LoadCount before, const LoadCount& after, std::uint64_t id, bool onto_vehicle) {
    auto &from = onto_vehicle ? before.hand : before.vehicle, &to = onto_vehicle ? before.vehicle : before.hand;
    const auto at = std::ranges::find(from, id);
    if (at == from.end() || std::ranges::find(to, id) != to.end()) return false;
    from.erase(at);
    to.push_back(id);
    return SamePieces(before.vehicle, after.vehicle) && SamePieces(before.hand, after.hand) && SamePieces(before.others, after.others);
}

// Whether nothing has moved: the game refused, and all is where it was.
inline bool NothingMoved(const LoadCount& before, const LoadCount& after) {
    return SamePieces(before.vehicle, after.vehicle) && SamePieces(before.hand, after.hand) && SamePieces(before.others, after.others);
}

}  // namespace core
