// The game gives textures back while the card is short of what the picture needs, and an end is never the cause of a new beginning.
#include <cstdio>
#include <cstdlib>

#include "ds2/texture_room.h"
#ifdef DS2VR_WITH_REPLAYS
#include "recorded_room.h"
#endif

namespace {

using ds2::TextureReserve;
using Now = TextureReserve::Now;

void Check(bool ok, const char* why) {
    if (ok) return;
    std::fprintf(stderr, "texture_reserve: %s\n", why);
    std::exit(1);
}

// In a pair with so much free, where the picture's form needs `needs`.
Now Pair(std::int64_t free, std::int64_t needs = ds2::kRoomToKeep + ds2::kRoomAhead) { return {free, needs, true, false}; }
Now Flat(std::int64_t free) { return {free, ds2::kWindowsPushes, false, false}; }
Now Crowded(Now now) { return now.crowded = true, now; }

void Begins() {
    Check(!TextureReserve{}.Holds(Pair(1200, 1200), 1), "with room enough the game keeps its own number");
    Check(TextureReserve{}.Holds(Pair(1199, 1200), 1), "it begins when the form needs more");
    Check(!TextureReserve{}.Holds(Pair(100, 0), 1), "but not for a card that nobody can read");
    Check(!TextureReserve{}.Holds(Flat(TextureReserve::kInLoad), 1) && TextureReserve{}.Holds(Flat(TextureReserve::kInLoad - 1), 1), "in a load it begins sooner");
    Check(TextureReserve{}.Holds(Crowded(Pair(4000)), 1), "and it does when other programs keep the card busy, whatever is free");
    Check(!TextureReserve{}.Holds(Crowded(Flat(4000)), 1), "which nobody can tell without pairs");
}

void Ends() {
    TextureReserve reserve;
    Check(reserve.Holds(Pair(700), 1), "it holds");
    Check(reserve.Holds(Pair(TextureReserve::kEnough - 1), 60000), "what it freed itself does not end it");
    Check(reserve.Holds(Pair(TextureReserve::kEnough), 61000) && reserve.Holds(Pair(TextureReserve::kEnough), 70999), "a lot of room has to last");
    Check(reserve.Holds(Pair(2000), 71000) && reserve.Holds(Pair(TextureReserve::kEnough), 72000), "and is counted anew when it was gone");
    Check(reserve.Holds(Crowded(Pair(TextureReserve::kEnough)), 82000) && reserve.Holds(Pair(TextureReserve::kEnough), 83000), "a crowded card counts as none");
    Check(!reserve.Holds(Pair(TextureReserve::kEnough), 93000), "then it ends");
    Check(reserve.Holds(Pair(700), 100000) && reserve.Holds(Flat(6000), 101000) && reserve.Holds(Flat(6000), 160999) && reserve.Holds(Pair(700), 161000),
          "a terminal ends nothing, whatever is free there");
    Check(reserve.Holds(Flat(100), 162000) && !reserve.Holds(Flat(100), 222000), "a minute without a pair does");
    Check(!reserve.Holds(Flat(100), 223000) && !reserve.Holds(Flat(100), 300000), "and what the game takes again in its menu is no new beginning");
    Check(reserve.Holds(Pair(700), 301000), "the next pair is");
}

// A card whose free room falls by all that the game takes again after an end, and rises by it at a beginning.
void NoSwinging() {
    constexpr std::int64_t kNeeds[]{ds2::kWindowsPushes, ds2::kRoomToKeep + ds2::kRoomAhead, ds2::kRoomToBegin,
                                    ds2::RoomFor({false, false, false}, ds2::PictureForm::OneEye)};
    for (std::int64_t base = 0; base <= 7000; base += 10) {
        for (const auto needs : kNeeds) {
            TextureReserve reserve;
            bool held = false;
            int changes = 0;
            for (std::uint64_t ms = 1; ms < 200000; ms += 500) {
                const bool now = reserve.Holds(Pair(base + (held ? TextureReserve::kTakes : 0), needs), ms);
                changes += now != held, held = now;
            }
            Check(changes <= 1, "it goes back and forth on a card whose load stands still");
        }
    }
}

#ifdef DS2VR_WITH_REPLAYS
// The free memory of a whole evening in the headset, had he kept the larger eyes from his first choice on. Their own textures come off it,
// and the least that came back at 3500 goes on while the reserve holds.
void HisEvening() {
    constexpr std::int64_t kTheirTextures = 190, kBack = 770;
    TextureReserve reserve;
    int begun = 0, ended = 0;
    bool held = false, chosen = false;
    for (const auto& row : kRecordedRoom) {
        chosen |= row.form == 3;
        if (!chosen) continue;
        const bool now = reserve.Holds(Pair(row.free - kTheirTextures + (held ? kBack : 0)), static_cast<std::uint64_t>(row.at) * 1000);
        begun += now && !held, ended += held && !now, held = now;
    }
    Check(begun == 1 && ended == 0, "in his evening of 24 December it begins once and stays");
}
#endif

}  // namespace

int main() {
    Begins();
    Ends();
#ifdef DS2VR_WITH_REPLAYS
    HisEvening();
#endif
    NoSwinging();
    std::puts("texture_reserve: ok");
}
