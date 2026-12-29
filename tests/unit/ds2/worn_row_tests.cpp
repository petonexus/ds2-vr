// The pod, the canteen and what else he wears go out of sight for as long as only his hands are drawn, and come back by the game's
// own next pass. The game's two functions are stand-ins, at the distance from each other that the real ones have.
#include "ds2/worn_row.h"

#include <windows.h>

#include <algorithm>
#include <array>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>

#include "decima/worn_row.h"
#include "ds2/steering.h"

namespace {
alignas(8) std::array<std::uint8_t, 0x100> player{}, other{};
bool another_camera = false;
}  // namespace

namespace ds2 {
const void* PlayerEntity() { return player.data(); }
bool AnotherCamera() { return another_camera; }
}  // namespace ds2

namespace {

void Check(bool ok, const std::string& why) {
    if (ok) return;
    std::fprintf(stderr, "worn row: %s; %s\n", why.c_str(), ds2::DescribeWornRow().c_str());
    std::exit(1);
}

void Put(auto& bytes, std::size_t at, const auto& value) { std::memcpy(bytes.data() + at, &value, sizeof value); }
std::uintptr_t At(const void* where) { return reinterpret_cast<std::uintptr_t>(where); }

constexpr std::uint32_t kName = 0x2C3E768D, kOthers = 0x1234;
constexpr std::uint16_t kMesh = 40, kLoose = 70;

// One piece: its entity with two components, and the names that hide its mesh.
struct Piece {
    alignas(8) std::array<std::uint8_t, 0x100> entity{};
    alignas(8) std::array<std::uint8_t, 0x100> mesh{}, body{};
    std::array<std::uint16_t, 2> types{kMesh, kLoose};
    std::array<const void*, 2> components{};
    std::array<std::uint32_t, 8> names{};
    bool wanted = true;  // by the game itself

    void Wear(const void* parent) {
        components = {mesh.data(), body.data()};
        Put(entity, 0x80, parent);
        Put(entity, 0xA8, components.data());
        Put(entity, 0xB0, std::int32_t{2});
        Put(entity, 0xB8, types.data());
        Put(mesh, 0x68, names.data());
    }
    int count() const { return *reinterpret_cast<const std::int32_t*>(mesh.data() + 0x60); }
    bool hidden() const { return std::find(names.begin(), names.begin() + count(), kName) != names.begin() + count(); }
};
std::array<Piece, 19> row;
alignas(8) std::array<std::uint8_t, 0x1500> equipment{};

int asked = 0;
void GameShows(void* mesh, bool shown, const std::uint32_t* name) {
    ++asked;
    auto* count = reinterpret_cast<std::int32_t*>(static_cast<std::uint8_t*>(mesh) + 0x60);
    auto* names = *reinterpret_cast<std::uint32_t**>(static_cast<std::uint8_t*>(mesh) + 0x68);
    auto* end = names + *count;
    auto* found = std::find(names, end, *name);
    if (shown && found != end) *found = names[--*count];
    if (!shown && found == end) names[(*count)++] = *name;
}
// The game's pass, as far as its last request goes.
void GamePasses(void*, float) {
    for (std::size_t i = 0; i < row.size(); ++i) {
        const void* parent = *reinterpret_cast<const void**>(row[i].entity.data() + 0x80);
        const bool on_him = parent == player.data() || (i == 6 && parent == row[0].entity.data());
        if (on_him && !*reinterpret_cast<const std::uintptr_t*>(row[i].body.data() + 0x50)) GameShows(row[i].mesh.data(), row[i].wanted, &kName);
    }
}

void (*detour)(void*, float) = nullptr;
std::uint8_t* image = nullptr;

void Jump(std::size_t at, const void* to) {
    std::array<std::uint8_t, 12> code{0x48, 0xB8, 0, 0, 0, 0, 0, 0, 0, 0, 0xFF, 0xE0};
    std::memcpy(code.data() + 2, &to, 8);
    std::memcpy(image + at, code.data(), code.size());
}

void Hook(std::size_t show_at) {
    static live::Host host{};
    static std::atomic<std::int32_t> inside = 0;
    static std::size_t shows;
    shows = show_at;
    host.inside = &inside;
    host.log = [](const char*) {};
    host.guard = [](void (*body)(void*), void* context) { body(context); return true; };
    host.find = [](const char* name, const char*) -> void* {
        return name == decima::kWornPass.name ? image + 0xF6E580 : name == decima::kShowMesh.name ? image + shows : nullptr;
    };
    host.hook = [](void* place, void* mine, void** original) {
        *original = place;
        detour = reinterpret_cast<void (*)(void*, float)>(mine);
        return true;
    };
    ds2::StartWornRow(host);
}

std::string Drawn() {
    detour(equipment.data(), .011f);
    std::string drawn;
    for (const auto& piece : row) drawn += piece.hidden() ? '.' : 'x';
    return drawn;
}
}  // namespace

int main() {
    image = static_cast<std::uint8_t*>(VirtualAlloc(nullptr, 0x4600000, MEM_RESERVE, PAGE_EXECUTE_READWRITE));
    for (std::size_t at : {0xF6E000, 0x1CC7000, 0x1CC8000, 0x421C000, 0x4487000}) VirtualAlloc(image + at, 0x1000, MEM_COMMIT, PAGE_EXECUTE_READWRITE);
    Jump(0xF6E580, reinterpret_cast<const void*>(&GamePasses));
    Jump(0x1CC7E30, reinterpret_cast<const void*>(&GameShows));
    Jump(0x1CC8630, reinterpret_cast<const void*>(&GameShows));
    const std::array<std::uint16_t, 2> mesh{kMesh, 0}, loose{kLoose, 0};
    std::memcpy(image + 0x4487B70, mesh.data(), 4);
    std::memcpy(image + 0x421C9D0, loose.data(), 4);

    Put(equipment, 0xB78, player.data());
    for (std::size_t i = 0; i < row.size(); ++i) {
        row[i].Wear(player.data());
        Put(equipment, 0x58 + 0x20 * i, row[i].entity.data() + 0x20);
    }
    row[6].Wear(row[0].entity.data());   // hangs from the first piece, and so on him
    row[7].Wear(other.data());           // lies in a rack
    Put(row[8].body, 0x50, At(&other));  // has come off him
    row[9].wanted = false;               // the game itself hides it
    Put(equipment, 0x58 + 0x20 * 10, nullptr);
    Put(row[11].names, 0, kOthers);      // someone else hides this one as well
    Put(row[11].mesh, 0x60, std::int32_t{1});

    Hook(0x1CC8630);
    Check(!detour, "a build with another distance between the two is left alone");
    Hook(0x1CC7E30);
    Check(detour, "the pass is followed");
    const std::string all = "xxxxxxxxx.xxxxxxxxx";
    Check(Drawn() == all, "he wears what the game shows");

    ds2::HideWornRow(GetTickCount64() + 60'000);
    Check(Drawn() == ".......xx.x........", "with only his hands drawn all that hangs on him goes: " + Drawn());
    Check(ds2::DescribeWornRow().find("\"on_him\": 522879, \"hidden\": 522879") != std::string::npos, "the report names every piece");
    Check(row[11].count() == 2, "the names of others stay");
    another_camera = true;
    Check(Drawn() == all, "a scene of the game has him whole");
    another_camera = false;
    Check(Drawn() == ".......xx.x........", "and back");
    ds2::HideWornRow(GetTickCount64() - 1);
    Check(Drawn() == all && row[11].count() == 1, "the game's own next pass gives everything back");
    Check(ds2::DescribeWornRow().find("\"hidden\": 512") != std::string::npos, "and the one that it hides itself stays hidden");

    ds2::HideWornRow(GetTickCount64() + 60'000);
    Put(equipment, 0xB78, other.data());
    asked = 0;
    GamePasses(nullptr, 0);
    const int own = asked;
    asked = 0;
    detour(equipment.data(), .011f);
    Check(asked == own, "another wearer's equipment is left alone");
    Put(equipment, 0xB78, player.data());
    ds2::StopWornRow();
    Check(Drawn() == all, "without the mod nothing stays hidden");
    std::puts("worn row: ok");
}
