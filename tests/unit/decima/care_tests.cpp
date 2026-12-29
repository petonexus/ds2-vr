// The offer, the limits and the camera of the care action, in a stand-in for the game's memory.
#include "decima/care.h"
#include "decima/care_pod.h"
#include "decima/record.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <limits>
#include <optional>
#include <vector>

namespace {

void Check(bool ok, const char* why) {
    if (ok) return;
    std::fprintf(stderr, "care: %s\n", why);
    std::exit(1);
}

using Address = std::uintptr_t;
using Block = std::vector<std::byte>;
Address At(const Block& block) { return reinterpret_cast<Address>(block.data()); }
template <class T>
void Put(Block& block, std::size_t offset, T value) {
    Check(offset + sizeof value <= block.size(), "fixture write is in range");
    std::memcpy(block.data() + offset, &value, sizeof value);
}
template <class T>
T Get(const Block& block, std::size_t offset) {
    T value;
    std::memcpy(&value, block.data() + offset, sizeof value);
    return value;
}

constexpr std::size_t kChosen = 0x25140 + 253 * 0xD8;  // what the pad has chosen for the button

struct Game {
    Block player = Block(0x5800), pad = Block(0xB6C40), controller = Block(0xA530), equipment = Block(0x14C0), config = Block(0x410);
    Block options = Block(0x100), controls = Block(0x20), mode = Block(0x3000), module = Block(0x100), page = Block(0x10);
    Block actions = Block(0x100), plugin = Block(0x148), state = Block(0xF0), parameters = Block(0x7080);
    std::int32_t kind = 2;
    std::uint8_t other = 0;
    Address options_at = At(options);
    decima::CareTables tables{0xA010, 0xB020, 0xC030, reinterpret_cast<Address>(&kind), reinterpret_cast<Address>(&other),
                              reinterpret_cast<Address>(&options_at), 0xD040, 0xE050};

    Game() {
        Put(player, 0x56E0, At(pad));
        Put(player, 0x5658, At(controller));
        Put(player, 0x5718, At(equipment));
        Put(pad, 0, tables.pad);
        Put(controller, 0, tables.controller);
        Put(controller, 0x73A0, At(actions));
        Put(actions, 0xC8, At(plugin));
        Put(plugin, 0, tables.plugin);
        Put(plugin, 8, std::uint8_t{1});
        Put(plugin, 0x28, At(controller));
        Put(plugin, 0x118, std::uint8_t{1});
        Put(plugin, 0x11A, std::uint16_t{1});
        Put(plugin, 0x140, At(state));
        Put(state, 0x10, At(plugin));
        Put(state, 0x5C, .5f);
        Put(player, 0x56C8, At(parameters));
        Put(parameters, 0, tables.parameters);
        Put(parameters, 0x5D0, 4u);
        Put(controller, 0x5B40, At(page));  // the walk's page, number 0
        Put(controller, 0x94 + 7 * 4, 1u << 29);  // it has the button
        Put(equipment, 0, tables.equipment);
        Put(equipment, 0xD58, At(config));
        Put(equipment, 0x1134, 1.5f);
        Put(config, 0x200, .75f);
        Put(config, 0x204, 4.f);
        Put(options, 0xA0, At(controls));
        Put(pad, kChosen + 4, 253);
        Put(pad, kChosen + 8, 0x5A);
        Put(module, 8, At(mode));
        Put(module, 0x18, At(player));
        Act(1);
        Ask(184);
    }
    void Act(int action) { Put(controller, 0x7548, action); }
    void Ask(std::uint16_t set) { Put(mode, 0x79C, set); }
    std::uint16_t asked() const { return Get<std::uint16_t>(mode, 0x79C); }
    void Turn(std::uint32_t id) {
        Put(mode, 0xDB0, 0x1Cu);
        Put(mode, 0xE7C, id);
        Put(mode, 0xB84, std::uint8_t{1});
        Put(mode, 0xB88, id);
    }
    bool turns() const { return (Get<std::uint32_t>(mode, 0xDB0) & 8) || Get<std::uint8_t>(mode, 0xB84); }
    std::optional<decima::CareState> Read() const { return decima::ReadCare(At(player), tables); }
    std::optional<decima::CareRun> Run() const { return decima::RunningCare(At(player), tables); }
    bool Take() const { return decima::TakeThePod(At(player), tables); }
    bool End() const { return decima::EndCare(At(player), tables); }
};

void Offer() {
    Game game;
    const auto now = game.Read();
    Check(now && now->offered && !now->active, "the pad's chosen button with the words of the care action is its offer");
    Check(now->pace == 1.5f && now->least == .75f && now->most == 4 && now->stick, "with the pace of the stick and the limits for it");
    const auto refuses = [](const char* why, auto change) {
        Game other;
        change(other);
        const auto read = other.Read();
        Check(!read || !read->offered, why);
    };
    refuses("other words on the same button are none", [](Game& g) { Put(g.pad, kChosen + 8, 0x11); });
    refuses("a button that is shown but refused is none", [](Game& g) { Put(g.pad, kChosen + 0x16, std::uint8_t{1}); });
    refuses("a record left behind on a page without the button is none", [](Game& g) { Put(g.controller, 0x94 + 7 * 4, 0u); });
    refuses("nor is one of another page", [](Game& g) { Put(g.pad, kChosen + 1, std::uint8_t{3}); });
    refuses("nor one that the pad is writing", [](Game& g) { Put(g.pad, 0x2510E, std::uint8_t{1}); });
    refuses("nor one in another action", [](Game& g) { g.Act(14); });
    refuses("nor another build's pad", [](Game& g) { Put(g.pad, 0, Address{0x77}); });
    game.Act(7);
    Check(game.Read()->active && !game.Read()->offered, "the action itself is told from its offer");
    Put(game.pad, 0x2510E, std::uint8_t{1});
    Check(game.Read()->active, "also while the pad writes");
    Put(game.config, 0x204, std::numeric_limits<float>::quiet_NaN());
    Check(game.Read()->active && !game.Read()->most, "limits that are no numbers are not known");
    Check(!decima::ReadCare(0, game.tables), "no player says nothing");
    Check(!game.Read()->counts && !game.Read()->locked && !game.Read()->ahead, "a rock that the game does not count is told");
    Put(game.equipment, 0xD60, std::uint8_t{1});
    Put(game.controller, 0x3188, .5f);
    Put(game.controller, 0x7358, 0x11u);
    Check(game.Read()->counts && game.Read()->locked && game.Read()->ahead == .5f, "from one that it counts, with the stick and its lock");
}

// The game counts and ends only in its second phase, which waits for a camera that looks down.
void Phases() {
    Game game;
    Check(!game.Run() && !game.Take() && !game.End(), "a walk has no care action to go on with or to end");
    game.Act(7);
    Check(game.Run() && game.Run()->phase == 1 && !game.Run()->room, "the action first only looks at the pod");
    Check(game.Take() && Get<std::uint16_t>(game.plugin, 0x11A) == 2, "it is asked to go on as the game asks it");
    Check(!game.Take(), "once");
    Put(game.plugin, 0x118, std::uint8_t{2});
    Put(game.state, 0x58, std::uint8_t{3});
    Check(game.Run()->phase == 2 && game.Run()->stage == 3, "the rocking is a stage of the second phase");
    Check(!Get<std::uint8_t>(game.plugin, 0xA) && game.End() && Get<std::uint8_t>(game.plugin, 0xA) == 1, "it can be ended there");
    const auto leaves = [](const char* why, auto change) {
        Game other;
        other.Act(7);
        change(other);
        const auto wanted = Get<std::uint16_t>(other.plugin, 0x11A);
        Check(!other.Take() && Get<std::uint16_t>(other.plugin, 0x11A) == wanted, why);
    };
    leaves("an end that the game wants stays", [](Game& g) { Put(g.plugin, 0x11A, std::uint16_t{0}); });
    leaves("a phase that has not run yet runs first", [](Game& g) { Put(g.state, 0x5C, 0.f); });
    leaves("the private room has an action of its own", [](Game& g) { Put(g.state, 0xE1, std::uint8_t{1}); });
    leaves("without the game's first person it is not the mod's", [](Game& g) { Put(g.parameters, 0x5D0, 0u); });
    leaves("another plugin is left alone", [](Game& g) { Put(g.plugin, 0, Address{0x77}); });
    leaves("nor one of another player", [](Game& g) { Put(g.plugin, 0x28, Address{0x77}); });
    leaves("nor one whose state is another's", [](Game& g) { Put(g.state, 0x10, Address{0x77}); });
    leaves("a second phase that the game takes back goes back", [](Game& g) { Put(g.plugin, 0x118, std::uint8_t{2}); });
    leaves("nor one that has ended", [](Game& g) { Put(g.plugin, 8, std::uint8_t{0}); });
    Game back;
    back.Act(7);
    Put(back.plugin, 0x118, std::uint8_t{2});
    Put(back.state, 0x58, std::uint8_t{4});
    Check(!back.End() && !Get<std::uint8_t>(back.plugin, 0xA), "an action that already puts the pod back ends by itself");
    Game looks;
    looks.Act(7);
    Check(looks.End() && Get<std::uint8_t>(looks.plugin, 0xA) == 1, "one that only looks can be ended too");
}

void Stick() {
    Game game;
    for (const int kind : {-1, 2, 3, 6, 7}) game.kind = kind, Check(game.Read()->stick, "a pad without a motion sensor rocks by the stick");
    for (const int kind : {0, 1, 4, 5}) {
        game.kind = kind;
        Check(!game.Read()->stick, "one with a sensor rocks by it");
        Put(game.controls, 0xE, std::uint8_t{1});
        Check(game.Read()->stick, "unless the player chose the stick");
        Put(game.controls, 0xE, std::uint8_t{0});
        game.other = 1;
        Check(game.Read()->stick, "or another input is in use");
        game.other = 0;
    }
}

void Camera() {
    Game game;
    const auto keep = [&] { return decima::KeepWalkingSet(game.module.data()); };
    Check(!keep() && game.asked() == 184, "outside the action a request is the game's own");
    game.Act(7);
    Check(keep() && game.asked() == 299, "in it the camera of the walk stays");
    Check(!keep(), "and nothing is written twice");
    for (const std::uint16_t set : {std::uint16_t{185}, std::uint16_t{194}, std::uint16_t{190}}) {
        game.Ask(set);
        Check(!keep() && game.asked() == set, "another request stays: a room's, the terminal's");
    }
    const auto forget = [&](bool just_over = false) { return decima::ForgetCareTurn(game.mode.data(), game.player.data(), just_over); };
    game.Turn(0x2040BD48);
    Check(forget() && !game.turns() && Get<std::uint32_t>(game.mode, 0xDB0) == 0x14, "the turn to the pod is forgotten, and no other request with it");
    Check(!forget(), "once");
    game.Turn(0x1234);
    Check(!forget() && game.turns(), "a turn that something else asked for goes on");
    game.Turn(0xFFFFFFFF);
    Put(game.mode, 0xDB0, 0x14u);
    Check(forget() && !game.turns(), "one that the action's own limits stopped has lost its id and is forgotten too");
    game.Act(1);
    game.Turn(0x2040BD48);
    Check(!forget() && game.turns(), "a walker's turn is the game's own");
    Check(forget(true) && !game.turns(), "but for the one to the front that the action asks for as it ends");
    game.Turn(0xFFFFFFFF);
    Check(!forget(true) && game.turns(), "and no other then");
    game.Act(14);
    game.Turn(0x2040BD48);
    Check(!forget(true) && game.turns(), "nor when he is in a vehicle by then");
    Check(!forget() && game.turns(), "so does a vehicle's, under the same id");
}

// The pod hangs from a joint of the player by the mover that hangs the arm of the sensor too.
void Pod() {
    struct Type {
        decima::Record record{};
        alignas(8) std::array<std::uint8_t, 8> method{0x48, 0x8D, 0x05, 0, 0, 0, 0, 0xC3};
        Address table[2]{reinterpret_cast<Address>(method.data()), 0};
        explicit Type(unsigned size) {
            record.kind = 4;
            record.size = size;
            const auto reach = static_cast<std::int32_t>(reinterpret_cast<Address>(&record) - (reinterpret_cast<Address>(method.data()) + 7));
            std::memcpy(method.data() + 3, &reach, sizeof reach);
        }
    };
    static Type mover_type(0x280), plain(0x330), attached(0x3D0);

    using Row = std::array<float, 4>;
    using Matrix = std::array<Row, 4>;
    const Matrix hook{Row{0, 1, 0, 0}, Row{-1, 0, 0, 0}, Row{0, 0, 1, 0}, Row{.1f, .02f, -.03f, 1}};
    const Matrix none{Row{1, 0, 0, 0}, Row{0, 1, 0, 0}, Row{0, 0, 1, 0}, Row{0, 0, 0, 1}};
    struct Fixture : Game {
        Block pod = Block(0x400), mover = Block(0x280), component = Block(0x100), bound = Block(0x20);
        Fixture(const Matrix& hook, const Matrix& none) {
            tables.mover = reinterpret_cast<Address>(&mover_type.record);
            tables.attached = reinterpret_cast<Address>(&attached.record);
            Put(equipment, 0x98, At(pod) + 0x20);
            Put(equipment, 0xBB8, At(component));
            Put(component, 0x48, At(pod));
            Put(pod, 0xC0, At(mover));
            Put(pod, 0, reinterpret_cast<Address>(plain.table));
            Put(mover, 0, reinterpret_cast<Address>(mover_type.table));
            Put(mover, 0x48, At(pod));
            Put(mover, 0x60, none);
            Put(mover, 0xA0, std::uint8_t{1});
            Put(mover, 0xE0, hook);
            Put(mover, 0x1A0, At(bound));
            Put(bound, 0x10, 37);
        }
        std::optional<decima::PodHang> Read() const { return decima::ReadPodHang(At(player), tables); }
        void Leave(Address next) { Put(pod, 0, reinterpret_cast<Address>(attached.table)), Put(pod, 0x350, next); }
    };
    Fixture game(hook, none);
    const auto hang = game.Read();
    Check(hang && hang->entity == At(game.pod) && hang->mover == At(game.mover) && hang->joint == 37 && hang->plain,
          "the pod's own mover and the joint that carries it");
    Fixture waits(hook, none), small(hook, none);
    waits.Leave(0);
    Check(waits.Read().has_value(), "and the same for a pod whose type can wait for a parent, when none does");
    Put(small.pod, 0x350, At(small.bound));
    Check(small.Read().has_value(), "a plain entity ends before that place: what lies there is another object's and says nothing");
    const auto turned = core::Rotate(hang->hook.orientation, {1, 0, 0});
    Check(core::Length(turned - core::Vec3{0, 1, 0}) < 1e-4f && core::Length(hang->hook.position - core::Vec3{.1f, .02f, -.03f}) < 1e-5f,
          "with the hook in that joint, whose rows are the pod's axes");
    Check(core::Length(hang->local.position) == 0 && hang->local.orientation.w == 1, "and nothing between the two");

    const auto whole = game.mover;
    const core::Pose place{{0, 0, .6f, .8f}, {.2f, -.1f, .05f}};
    decima::HangPod(*hang, place, false);
    const auto moved = game.Read();
    Check(moved && !moved->plain && core::Length(moved->local.position - place.position) < 1e-5f &&
          core::Length(core::Rotate(moved->local.orientation, {1, 0, 0}) - core::Rotate(place.orientation, {1, 0, 0})) < 1e-4f,
          "another place on the hook is read as it was written");
    Check(Get<float>(game.mover, 0x90) == .2f && Get<float>(game.mover, 0x9C) == 1 && Get<std::uint8_t>(game.mover, 0xA0) == 0,
          "its last row is the place, and the mover no longer takes it for none");
    decima::HangPod(*moved, hang->local, hang->plain);
    Check(game.mover == whole, "and the game's own is back to the last byte");
    decima::HangPod(*hang, {{}, {std::numeric_limits<float>::quiet_NaN(), 0, 0}}, false);
    Check(game.mover == whole, "a place that is no number is not written");

    // What the mod wrote is given back on the game's thread, whichever thread ends the hold.
    const auto lent = [&](Fixture& on) {
        decima::PodLoan loan;
        const auto at = loan.Read(At(on.player), on.tables);
        Check(at && !loan.out() && core::Length(loan.game()->position) == 0, "the game's own place is kept before the first change");
        loan.Put(*at, place);
        Check(loan.out() && loan.Read(At(on.player), on.tables) && core::Length(loan.game()->position) == 0, "and not taken for the mod's");
        return loan;
    };
    {
        Fixture on(hook, none);
        const auto before = on.mover;
        auto loan = lent(on);
        const auto held = on.mover;
        loan.Settle(At(on.player), on.tables);
        Check(on.mover == held && loan.out(), "a pod that the hands still have is not given back");
        loan.Leave();
        Check(loan.left() && on.mover == held, "leaving it writes nothing, as that can be on the headset's thread");
        loan.Settle(At(on.player), on.tables);
        Check(on.mover == before && !loan.left() && !loan.out(), "the game's thread gives it back, to the last byte");
        on.mover = held;
        loan.Settle(At(on.player), on.tables);
        Check(on.mover == held, "once");
    }
    const auto keeps = [&](const char* why, auto change) {
        Fixture on(hook, none);
        auto loan = lent(on);
        loan.Leave();
        change(on);
        const auto as_is = on.mover;
        loan.Settle(At(on.player), on.tables);
        Check(on.mover == as_is && !loan.left(), why);
    };
    keeps("a pod that the game has moved since stays where it is", [&](Fixture& on) { auto moved = none; moved[3] = {.4f, 0, 0, 1}; Put(on.mover, 0x60, moved); });
    keeps("a pod on its way to another parent is the game's", [](Fixture& on) { on.Leave(At(on.bound)); });
    keeps("as is one whose equipment is gone", [](Fixture& on) { Put(on.equipment, 0x98, Address{0}); });
    {
        Fixture first(hook, none), second(hook, none);
        auto loan = lent(first);
        loan.Leave();
        const auto was = first.mover;
        Put(second.mover, 0x60, Get<Matrix>(first.mover, 0x60));
        const auto fresh = second.mover;
        loan.Settle(At(second.player), second.tables);
        Check(first.mover == was && second.mover == fresh && !loan.left(), "after a load the old player's pod is not written, nor the new one's");
        Fixture same(hook, none);
        loan = lent(same);
        loan.Leave();
        Put(same.pod, 0xC0, At(second.mover));  // the same player, with another mover at the pod
        Put(second.mover, 0x48, At(same.pod));
        const auto other = second.mover;
        loan.Settle(At(same.player), same.tables);
        Check(second.mover == other, "nor another mover, even with the same place in it");
    }

    const auto refuses = [&](const char* why, auto change) {
        Fixture other(hook, none);
        change(other);
        const char* said = nullptr;
        Check(!decima::ReadPodHang(At(other.player), other.tables, &said) && said, why);
    };
    refuses("another build's equipment", [](Fixture& f) { Put(f.equipment, 0, Address{0x77}); });
    refuses("an entity that is not the pod's", [](Fixture& f) { Put(f.component, 0x48, At(f.bound)); });
    refuses("another kind of mover", [](Fixture& f) { f.tables.mover = 0; });
    refuses("a mover of something else", [](Fixture& f) { Put(f.mover, 0x48, At(f.bound)); });
    refuses("a pod on its way to another parent", [](Fixture& f) { f.Leave(At(f.bound)); });
    refuses("a hook without its joint", [](Fixture& f) { Put(f.bound, 0x10, -1); });
    refuses("a matrix that is no pose", [&](Fixture& f) { auto bad = none; bad[1] = {0, 2, 0, 0}; Put(f.mover, 0x60, bad); });
    Check(!decima::ReadPodHang(0, game.tables), "no player has none");
}

}  // namespace

int main() {
    Offer();
    Phases();
    Stick();
    Camera();
    Check(!decima::ResolveCareTables() && !decima::IsCareOffer(reinterpret_cast<const void*>(&main)), "a test executable must not identify as the game");
    std::puts("care: ok");
    Pod();
}
