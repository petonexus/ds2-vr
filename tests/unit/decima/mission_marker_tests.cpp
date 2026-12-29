// The marks of the missions, read from a stand-in laid out as the game's: system, its data, the manager inside it, 343 records.
#include "decima/mission_marker.h"

#include <array>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <limits>
#include <vector>

namespace {
using Block = std::vector<char>;
using Address = std::uintptr_t;
using State = decima::MarkState;

Address At(const Block& block) { return reinterpret_cast<Address>(block.data()); }
void Put(Block& block, std::size_t at, auto value) { std::memcpy(block.data() + at, &value, sizeof value); }
void Check(bool value, const char* reason) {
    if (value) return;
    std::fprintf(stderr, "mission marker: %s\n", reason);
    std::exit(1);
}

struct Fixture {
    static constexpr std::size_t kManager = 0x17C00, kStride = 0x90, kLast = 342;
    static constexpr std::uint64_t kMine = 0x10100000020, kOther = 0x200000020;
    Block slot = Block(8), system = Block(0x20), data = Block(kManager + 0x40), records = Block(343 * kStride);
    decima::MarkTables tables{};
    Fixture() {
        tables.orders.mission.active_slot = At(slot);
        tables.orders.mission.active = 100;
        tables.manager = 200;
        Put(slot, 0, At(system));
        Put(system, 0, Address{100});
        Put(system, 0x10, At(data));
        Put(data, kManager, Address{200});
        Put(data, kManager + 0x38, At(records));
    }
    void Mark(std::size_t index, std::uint64_t mission, std::uint16_t kind, std::array<float, 3> place, float radius = 0) {
        const auto at = index * kStride;
        Put(records, at + 0x10, place);
        Put(records, at + 0x30, std::uint32_t{1});
        Put(records, at + 0x40, std::uint8_t{2});
        Put(records, at + 0x42, kind);
        Put(records, at + 0x48, mission);
        Put(records, at + 0x60, radius);
    }
    decima::MissionMarks Read(std::uint64_t mission = kMine) const { return decima::ReadMissionMarks(tables, mission); }
};

}  // namespace

int main() {
    {
        const Fixture f;
        const auto marks = f.Read();
        Check(marks.state == State::Ready && !marks.used && marks.mine.empty(), "a list with nothing in use is read, and is empty");
    }
    {
        Fixture f;
        f.Mark(0, Fixture::kMine, 3, {1, 2, 3});
        f.Mark(7, Fixture::kOther, 4, {4, 5, 6});
        f.Mark(Fixture::kLast, Fixture::kMine, 4, {7, 8, 9}, 25);
        const auto marks = f.Read();
        Check(marks.used == 3 && marks.mine.size() == 2, "all in use are counted, to the last, and only the mission's own are given");
        Check(marks.mine[0] == decima::MissionMark{{1, 2, 3}, 0, 3, 2}, "the first one's place, kind and category");
        Check(marks.mine[1] == decima::MissionMark{{7, 8, 9}, 25, 4, 2}, "and the last one's, with its radius");
        Check(f.Read(0).used == 3 && f.Read(0).mine.empty(), "without a mission they are only counted");

        Put(f.records, 0x30, std::uint32_t{0xFE});
        Check(f.Read().used == 2 && f.Read().mine.size() == 1, "a record that is not in use keeps its old place and is passed over");
        Put(f.records, Fixture::kLast * Fixture::kStride + 0x14, std::numeric_limits<float>::infinity());
        Check(f.Read().state == State::Ready && f.Read().mine.empty(), "a place that is no number is none");
    }
    {
        Fixture f;
        f.Mark(0, Fixture::kMine, 3, {1, 2, 3});
        Put(f.data, Fixture::kManager, Address{201});
        Check(f.Read().state == State::Unreadable, "what begins with another table is not the manager");
        Put(f.data, Fixture::kManager, Address{200});
        Put(f.data, Fixture::kManager + 0x38, Address{8});
        Check(f.Read().state == State::Unreadable, "nor is a list that leads nowhere one");
        Put(f.data, Fixture::kManager + 0x38, At(f.records));
        Check(f.Read().state == State::Ready, "the stand-in reads again once it is right");
        Put(f.system, 0, Address{101});
        Check(f.Read().state == State::Unreadable, "another system has no such data");
        Put(f.slot, 0, Address{0});
        Check(f.Read().state == State::Unreadable, "nor has one that is not made yet");
    }
    {  // #139: the goal that the watch names
        Fixture f;
        const auto task = [&](std::size_t index, std::int32_t number) { Put(f.records, index * Fixture::kStride + 0x70, number); };
        const std::array<double, 3> me{100, 200, 10};
        f.Mark(0, Fixture::kMine, 4, {101, 200, 10});
        task(0, 2);
        f.Mark(1, Fixture::kMine, 3, {100, 260, 10}, 25);
        task(1, -1);
        f.Mark(2, Fixture::kMine, 4, {100, 230, 50});
        task(2, -1);
        f.Mark(3, Fixture::kMine, 7, {100, 201, 10});
        task(3, -1);
        auto goal = decima::FirstTaskMark(f.Read(), me);
        Check(goal && goal->task == -1 && goal->place[2] == 50, "of the first task's places the nearest, however near another task or thing is");
        Check(std::abs(decima::MetresTo(*goal, me) - 50) < .001f, "30 m ahead and 40 up are 50 m");
        task(1, 1);
        task(2, 1);
        Check(!decima::FirstTaskMark(f.Read(), me), "without a place of the first task there is none");
        Check(!decima::FirstTaskMark({State::Changed, 1, {{{1, 2, 3}, 0, 3, 2, -1}}}, me), "nor in a list that changed while it was read");
    }
    {  // X east, Y north, Z up. The camera at 10, 20, 30 looks east, so its right is south.
        decima::ViewFrustum east{{10, 20, 30}, {0, -1, 0}, {1, 0, 0}, {0, 0, 1}};
        const auto near = [](core::Vec3 a, core::Vec3 b) { return core::Length(a - b) < 1e-4f; };
        Check(near(decima::FromCamera(east, {17, 20, 30}), {0, 0, -7}), "what lies ahead of the camera is at -Z");
        Check(near(decima::FromCamera(east, {10, 16, 30}), {4, 0, 0}), "to its right at +X");
        Check(near(decima::FromCamera(east, {10, 20, 35}), {0, 5, 0}), "and above it at +Y");
        Check(decima::CompassHeading(east, {0, 0, -1}) == 90u, "the window ahead faces east");
        Check(decima::CompassHeading(east, {-1, 0, 0}) == 0u, "north through the left window");
        Check(decima::CompassHeading(east, {1, 0, 0}) == 180u, "south through the right one");
        Check(decima::CompassHeading(east, {0, 0, 1}) == 270u, "west behind");
        Check(!decima::CompassHeading(east, {0, 1, 0}), "no invented heading when looking straight up");
        Check(!decima::CompassHeading(east, {NAN, 0, 0}), "no bearing with a lost pose");
        decima::ViewFrustum cab{{}, {.4959f, .8674f, .0419f}, {-.8681f, .4965f, -.0034f}, {-.0238f, -.0347f, .9991f}};
        Check(decima::CompassHeading(cab, {0, 0, -1}) == 300u &&
              decima::CompassHeading(cab, {.9962f, 0, -.0872f}) == 25u &&
              decima::CompassHeading(cab, {-.9962f, 0, -.0872f}) == 215u, "the parked truck with the head turned 85 degrees");
    }
    Check(!decima::ResolveMarkTables(), "only the game has these types");
    std::puts("mission marker: all passed");
}
