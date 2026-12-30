// When the gloves-only view hides the body and when it gives it back. The file under test is taken in whole, so its hooks run
// here on made-up parts, with the player's state below instead of the game's.
#include "ds2/near_people.cpp"
#include "../decima/made_up_suit.h"

#include <cstdlib>
#include <cstring>
#include <string>

namespace {
struct Now {
    const void* player = nullptr;
    bool on_foot = true, striking = false, another_camera = false, board = false, option = true, on_rope = false;
    float body = 0;  // the way it faces, in degrees to the left
    bool sensor_hidden = false, row_hidden = false;
    unsigned seat = 0;
} g_now;
}  // namespace

namespace ds2 {
core::Fit PlayerFit() {
    core::Fit fit;
    fit.Set(core::FitKey::GlovesOnly, g_now.option);
    return fit;
}
const void* PlayerEntity() { return g_now.player; }
const void* FootPlayer(std::uint64_t) { return g_now.on_foot && !g_now.board && !g_now.another_camera ? g_now.player : nullptr; }
const void* RestPlayer(std::uint64_t now) { return g_now.striking ? nullptr : FootPlayer(now); }
bool AnotherCamera() { return g_now.another_camera; }
bool WalkersView() { return !g_now.board && !g_now.another_camera; }
bool RidingBoard(std::uintptr_t player) { return g_now.board && player && player == reinterpret_cast<std::uintptr_t>(g_now.player); }
unsigned RideCamera() { return g_now.seat; }
std::optional<decima::BodyFrame> PlayerBody() {
    const float a = g_now.body * std::numbers::pi_v<float> / 180;
    return decima::BodyFrame{{}, {std::cos(a), std::sin(a), 0}, {-std::sin(a), std::cos(a), 0}, {0, 0, 1}};
}
void HideShoulderSensor(std::uint64_t until) { g_now.sensor_hidden = until > GetTickCount64(); }
void HideWornRow(std::uint64_t until) { g_now.row_hidden = until > GetTickCount64(); }
void StartWornRow(const live::Host&) {}
void StopWornRow() {}
std::string DescribeWornRow() { return "{}"; }
RopeSeen LastRope(std::uint64_t) noexcept { return {.mode = g_now.on_rope ? 1 : -1}; }
}  // namespace ds2

namespace {
using namespace ds2;

constexpr decima::PlayerMeshTables kTables{0xA010, 0xB020, 0xC030, 0xD040, 0xD050, 0xD060, 0xD070, 0xD080, 0xD090, 0xD0A0, 0xD0B0, 0xD0C0, 0xD0D0};

void Check(bool ok, const char* why) {
    if (ok) return;
    std::fprintf(stderr, "gloves only: %s; status %s\n", why, VehicleFades().c_str());
    std::exit(1);
}

void Put(auto& block, std::size_t at, const auto& value) { std::memcpy(block.data() + at, &value, sizeof value); }

// A player who wears a glove that names parts 1 and 2 of his four.
struct Player {
    std::array<std::byte, 0x5800> entity{};
    std::array<std::byte, 0x2EB0> model{};
    std::array<std::byte, 0xC0> glove{};
    std::array<std::byte, 0x80> render{}, resource{};
    std::array<std::byte, 0xA0> asset{};
    std::array<std::byte, 0x30 * 4> parts{};
    std::array<std::byte, 0x18> variant{};
    std::array<std::uint32_t, 2> gloves{502, 503};
    std::array<std::uint32_t, 4> names{501, 502, 503, 504};
    std::array<void*, 1> components{glove.data()};

    Player() {
        Put(entity, 0x5720, model.data());
        Put(entity, 0xA8, components.data());
        Put(entity, 0xB0, 1u);
        Put(entity, 0xD8, render.data());
        Put(model, 0, kTables.model);
        Put(model, 0x48, entity.data());
        Put(glove, 0, kTables.glove);
        Put(glove, 0x48, entity.data());
        Put(glove, 0x30, resource.data());
        Put(glove, 0x50, std::uint8_t{2});
        Put(glove, 0x80, std::uint8_t{2});
        Put(glove, 0xB0, std::uint8_t{1});
        Put(resource, 0, kTables.glove_resource);
        Put(resource, 0x20, 1u);
        Put(resource, 0x28, variant.data());
        Put(variant, 0, std::uint8_t{2});
        Put(variant, 8, 2u);
        Put(variant, 0x10, gloves.data());
        Put(render, 0x30, asset.data());
        Put(render, 0x50, 4u);
        Put(render, 0x58, parts.data());
        Put(asset, 0x88, 4u);
        Put(asset, 0x90, names.data());
        for (std::size_t i = 0; i < names.size(); ++i) {
            Put(parts, i * 0x30 + 8, entity.data());
            Put(parts, i * 0x30 + 0x28, static_cast<std::int32_t>(i));
            Put(parts, i * 0x30 + 0x2D, std::uint8_t{1});
        }
        Put(model, 0x2CED, std::uint8_t{1});
    }

    // Which parts throw a shadow only, as a string of 0 and 1.
    std::string Shadows() const {
        std::string shadows;
        for (std::size_t i = 0; i < names.size(); ++i) shadows += parts[i * 0x30 + 0x2F] == std::byte{0} ? '0' : '1';
        return shadows;
    }
};

void SetShadow(void* part, bool shadow_only) { static_cast<std::byte*>(part)[0x2F] = shadow_only ? std::byte{1} : std::byte{0}; }

Player* g_resolved = nullptr;
bool g_native_shadow = false;

// As the game's resolver: it goes over the parts only when something asked it to.
void Resolver(void* component) {
    auto& dirty = static_cast<std::byte*>(component)[0x2CED];
    if (dirty == std::byte{0}) return;
    dirty = std::byte{0};
    for (std::size_t i = 0; i < g_resolved->names.size(); ++i) {
        live::Original<decima::SetMeshShadowOnly> original(SetShadow);
        OnSetMeshShadowOnly(original, g_resolved->parts.data() + i * 0x30, g_native_shadow);
    }
}

std::string Frame(Player& player) {
    g_resolved = &player;
    live::Original<decima::ApplyModelVisibility> original(Resolver);
    OnModelVisibility(original, player.model.data());
    return player.Shadows();
}

bool Says(const char* state) { return VehicleFades().find(std::string("\"state\": \"") + state + '"') != std::string::npos; }

void TheBodyGoesAndComesBack() {
    Player sam;
    g_now = {.player = sam.entity.data()};
    g_mesh_tables = kTables;
    KeepPeopleInSight(true);
    Check(Says("not seen yet"), "before the first frame nothing is known");
    Check(Frame(sam) == "1001" && Says("shown"), "only the gloves stay in sight");
    for (int i = 0; i < 3; ++i) Check(Frame(sam) == "1001", "and they stay so");

    g_now.striking = true;
    Check(Frame(sam) == "1001" && Frame(sam) == "1001" && Says("shown"), "a blow does not bring the body back");
    g_now.striking = false;

    struct Reason {
        const char* name;
        void (*leave)();
        void (*back)();
        const char* state;
    };
    constexpr Reason kReasons[]{
        {"the option goes off", [] { g_now.option = false; }, [] { g_now.option = true; }, "off"},
        {"a cutscene or another camera", [] { g_now.another_camera = true; }, [] { g_now.another_camera = false; }, "another camera"},
        {"a vehicle", [] { g_now.on_foot = false; }, [] { g_now.on_foot = true; }, "not on foot"},
        {"the board before stereo starts", [] { g_now.board = true; }, [] { g_now.board = false; }, "not on foot"},
        {"third person", [] { KeepPeopleInSight(false); }, [] { KeepPeopleInSight(true); }, "another camera"},
    };
    for (const auto& reason : kReasons) {
        reason.leave();
        Check(Frame(sam) == "0000" && Says(reason.state), reason.name);
        Check(Frame(sam) == "0000", reason.name);
        reason.back();
        Check(Frame(sam) == "1001" && Says("shown"), "the gloves alone again afterwards");
    }

    // Which parts are hands can change under the same glove, as when the mesh of a cuff finishes loading after its part is
    // shown. The game has no reason to go over the parts again by itself.
    sam.gloves[1] = 504;
    Check(Frame(sam) == "1010", "a part that turns out to be a hand comes into sight without waiting for the game");
    sam.gloves[1] = 503;
    Check(Frame(sam) == "1001", "and the other way round");

    // The glove comes off and nothing else of this body is known to be a hand.
    Put(sam.glove, 0x80, std::uint8_t{0});
    Check(Frame(sam) == "0000" && Says("no hand parts"), "without a hand in sight the body returns, and the status says why");
    Put(sam.glove, 0x80, std::uint8_t{2});
    Check(Frame(sam) == "1001", "the glove is worn again");
}

void OnlyTheLocalBoardRider() {
    Player rider, other;
    g_now = {.player = rider.entity.data(), .on_foot = false, .board = true};
    g_mesh_tables = kTables;
    KeepPeopleInSight(true);
    const auto picture = [](bool screen = false) {
        const auto now = GetTickCount64();
        GameEyes().Drew(true, now - DrawnEyes::kSettleMs, screen);
        GameEyes().Drew(true, now, screen);
    };
    picture();
    Check(Frame(rider) == "1001" && Says("shown"), "the board leaves both gloves in the rider's own view");
    Check(Frame(other) == "0000", "another model stays visible beside the rider");
    Put(rider.parts, 3 * 0x30 + 8, other.entity.data());
    Check(Frame(rider) == "1000", "a part belonging to another entity stays visible in the rider's part list");
    Put(rider.parts, 3 * 0x30 + 8, rider.entity.data());
    Put(rider.glove, 0x80, std::uint8_t{0});
    Check(Frame(rider) == "0000" && Says("no hand parts"), "unidentified hands keep the rider visible");
    Put(rider.glove, 0x80, std::uint8_t{2});
    Check(Frame(rider) == "1001", "the board view recovers as the gloves load");
    g_now.option = false;
    Check(Frame(rider) == "0000" && Says("off"), "turning off the option restores the rider");
    g_now.option = true;
    Check(Frame(rider) == "1001", "the rider can switch back without dismounting");
    picture(true);
    Check(Frame(rider) == "0000", "a pair for the cinema screen restores the rider");
    picture();
    KeepPeopleInSight(false);
    Check(Frame(rider) == "0000", "the board option stays off outside the player's view");
    KeepPeopleInSight(true);
    g_now.another_camera = true;
    Check(Frame(rider) == "0000", "another camera takes priority over the board");
    g_now.another_camera = false;
    for (auto seat : {181u, 182u}) {
        g_now.seat = seat;
        Check(Frame(rider) == "0000", "a wheeled camera takes priority during a ride change");
    }
    g_now.seat = 0;
    Check(Frame(rider) == "1001", "a confirmed board view can hide the rider again");
    g_now.board = false;
    Check(Frame(rider) == "0000", "losing the board view gives the body back");
    g_now.on_foot = true;
    Check(Frame(rider) == "1001", "the ordinary on-foot option still applies after a ride");
    StopNearPeople();
}

// He looks that far to the left of the wall and up. The neutral view points 20 degrees past the wall.
void Look(float left, float up, bool folded = false) {
    const auto turn = [](float degrees, core::Vec3 axis) {
        const float half = degrees * std::numbers::pi_v<float> / 360;
        return core::Quat{axis.x * std::sin(half), axis.y * std::sin(half), axis.z * std::sin(half), std::cos(half)};
    };
    const float a = (g_now.body + 20) * std::numbers::pi_v<float> / 180;
    decima::ViewFrustum neutral{};
    neutral.axis_right = {std::cos(a), std::sin(a), 0};
    neutral.axis_up = {0, 0, 1};
    neutral.axis_forward = {-std::sin(a), std::cos(a), 0};
    NoteEyes(neutral, {core::Multiply(turn(left - 20, {0, 1, 0}), turn(up, {1, 0, 0})), {}}, folded);
}

// Turning away from a wall while on the rope hides the body on either side.
void OnTheRopeALookBackLeavesTheHands() {
    Player sam;
    g_now = {.player = sam.entity.data(), .on_foot = false, .option = false, .on_rope = true, .body = 130};
    g_mesh_tables = kTables;
    KeepPeopleInSight(true);
    Look(0, 0);
    Check(Frame(sam) == "0000" && Says("off"), "before the wall he has his whole body");
#ifdef DS2VR_WITH_REPLAYS
#include "recorded_rope_looks.inl"
#else
    constexpr std::pair<float, float> angles[]{{90.f, -25.f}, {110.f, -10.f}, {-90.f, -30.f}, {-110.f, -15.f}};
#endif
    for (const auto [left, up] : angles) {
        Look(left, up);
        Check(Frame(sam) == "1001" && Says("shown"), "a look over the shoulder leaves only the hands");
        Check(g_now.sensor_hidden, "and no sensor at his shoulder either");
        Look(left > 0 ? 50.f : -50.f, up);
        Check(Frame(sam) == "1001", "and does not flicker on the way back");
        for (const float ahead : {35.f, 0.f, -35.f}) {
            Look(ahead, -60);
            Check(Frame(sam) == "0000", "with the wall before him the body is there, down to the boots");
        }
    }
    Look(angles[2].first, angles[2].second);
    g_now.on_rope = false, g_now.on_foot = true;
    Check(Frame(sam) == "0000" && Says("off"), "off the rope a look back leaves the body alone");
    g_now.on_rope = true, g_now.another_camera = true;
    Check(Frame(sam) == "0000", "nor is it touched for another camera");
    StopNearPeople();
}

// A folded body can otherwise cover the view on landing or while pulling up.
void ALandingLeavesTheHands() {
    Player sam;
    g_now = {.player = sam.entity.data(), .option = false};
    g_mesh_tables = kTables;
    KeepPeopleInSight(true);
    Look(0, -20);
    Check(Frame(sam) == "0000" && !g_now.sensor_hidden, "on his feet he has his whole body");
    Look(0, -20, true);
    Check(Frame(sam) == "1001" && g_now.sensor_hidden && g_now.row_hidden, "folded under his eyes he has only his hands");
    Look(0, -20);
    Check(Frame(sam) == "1001", "a frame or two later still");
    Sleep(300);
    Look(0, -20);
    Check(Frame(sam) == "0000", "and the body is back once it stands");
    StopNearPeople();
}

void ANewModelAfterALoad() {
    Player loaded;
    g_now.player = loaded.entity.data();
    Check(Frame(loaded) == "1001" && Says("shown"), "a loaded game hides its own new body");
    Player other;
    Check(Frame(other) == "0000" && Says("shown"), "someone else's body is never touched, nor is the answer for the player");
    Check(Frame(loaded) == "1001", "and his stays hidden");
    g_native_shadow = true;
    Put(loaded.model, 0x2CED, std::uint8_t{1});
    Check(Frame(loaded) == "1111", "when the game itself hides all of him, the gloves go too");
    g_native_shadow = false;
    Put(loaded.model, 0x2CED, std::uint8_t{1});
    Check(Frame(loaded) == "1001", "and they come back with it");
    StopNearPeople();
    Check(Frame(loaded) == "0000" && Says("no game table"), "leaving the headset gives the whole body back");
}

bool g_stuck = false, g_ran = false;  // a part below one that is not shown; whether the resolver went over the parts
void SetShown(void* part, bool shown) {
    if (g_stuck && shown) return;
    static_cast<std::byte*>(part)[0x2C] = static_cast<std::byte*>(part)[0x2D] = shown ? std::byte{1} : std::byte{0};
}
void Shown(void* part, bool shown) {  // as the game and the mod call it, with the hook in between
    live::Original<decima::SetMeshShown> original(SetShown);
    OnSetMeshShown(original, part, shown);
}

// The suit he wore in the headset, over hands of his own that the game does not draw. Its part list, for the resolver.
made_up::Suit* g_suit = nullptr;
bool g_tells_hands = false;  // whether the resolver has a word about his hands, or only what dressed him had
void SuitResolver(void* component) {
    auto& dirty = static_cast<std::byte*>(component)[0x2CED];
    if (dirty == std::byte{0}) return;
    dirty = std::byte{0};
    g_ran = true;
    for (std::size_t i = 0; i < 4; ++i) {
        auto* part = g_suit->parts.data() + i * 0x30;
        if (g_tells_hands && (i == 1 || i == 2)) Shown(part, false);
        live::Original<decima::SetMeshShadowOnly> original(SetShadow);
        OnSetMeshShadowOnly(original, part, false);
    }
}

// Which parts are drawn: shown, and not only their shadow.
std::string Drawn() {
    live::Original<decima::ApplyModelVisibility> original(SuitResolver);
    OnModelVisibility(original, g_suit->model.data());
    std::string drawn;
    for (std::size_t i = 0; i < 4; ++i)
        drawn += g_suit->parts[i * 0x30 + 0x2D] != std::byte{0} && g_suit->parts[i * 0x30 + 0x2F] == std::byte{0} ? '1' : '0';
    return drawn;
}

void HisOwnHandsUnderASuit() {
    std::uint32_t name = 7000;
    for (const bool tells : {false, true}) {
        made_up::Suit suit(name += 10);
        g_suit = &suit;
        g_tells_hands = tells;
        auto* const left = suit.parts.data() + 0x30;
        for (const std::size_t i : {1, 2}) made_up::Put(suit.parts, i * 0x30 + 0x2D, std::uint8_t{0});
        made_up::Put(suit.model, 0x2CED, std::uint8_t{1});
        g_now = {.player = suit.player.data(), .option = false};
        g_mesh_tables = kTables;
        g_set_mesh_shown = Shown;
        KeepPeopleInSight(true);
        Check(Drawn() == "1001", "the suit, as the game has it");
        g_now.option = true;
        Check(Drawn() == "0110" && Says("shown"), "with gloves only the suit goes and his own hands come");
        for (int i = 0; i < 3; ++i) Check(Drawn() == "0110", "and stay");
        Shown(left, false);
        Check(Drawn() == "0110", "also when the game hides them once more");
        g_now.option = false;
        Check(Drawn() == "1001", "off again, all is as it was");
        Check(Drawn() == "1001", "and stays so");

        g_now.option = true;
        made_up::Put(suit.model, 0x598, std::uint64_t{1});
        made_up::Put(suit.model, 0x2CED, std::uint8_t{1});
        Drawn();
        Check(left[0x2D] == std::byte{0}, "nothing of him is shown while the game hides all of him");
        made_up::Put(suit.model, 0x598, std::uint64_t{0});
        made_up::Put(suit.model, 0x2CED, std::uint8_t{1});  // a reason that comes or goes has the resolver run
        Check(Drawn() == "0110", "and they come with him");
        Drawn();
        static_cast<std::byte*>(static_cast<void*>(left))[0x2D] = std::byte{0};
        int runs = 0;
        for (int i = 0; i < 5; ++i) {
            g_stuck = true;
            Drawn();
            runs += std::exchange(g_ran, false);
        }
        g_stuck = false;
        Check(runs == 1, "a hand that cannot be shown does not have the resolver run in every frame");
        made_up::Put(suit.model, 0x2CED, std::uint8_t{1});
        Check(Drawn() == "0110", "and comes when it can");
        g_now.on_foot = false;
        Check(Drawn() == "1001", "in a vehicle he is whole");
        g_now.on_foot = true;
        Check(Drawn() == "0110", "and on foot again they are back");
        if (!tells) {
            Shown(left, true);  // the suit is taken off, and the game draws that hand itself
            Check(Drawn() == "0110", "a hand that the game shows too");
            g_now.option = false;
            Check(Drawn() == "1101", "is left to the game afterwards");
        }
        StopNearPeople();
    }
}

}  // namespace

int main() {
    TheBodyGoesAndComesBack();
    ANewModelAfterALoad();
    OnlyTheLocalBoardRider();
    OnTheRopeALookBackLeavesTheHands();
    ALandingLeavesTheHands();
    HisOwnHandsUnderASuit();
}
