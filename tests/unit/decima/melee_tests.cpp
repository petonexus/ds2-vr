#include "decima/melee.h"

#include <array>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <limits>
#include <vector>

namespace {

void Check(bool ok, const char* failure) {
    if (ok) return;
    std::fprintf(stderr, "melee: %s\n", failure);
    std::exit(1);
}

using Address = std::uintptr_t;
using Refusal = decima::FistWindow::Refusal;
constexpr decima::MeleeTables kTables{0x1111, 0x2222, 0x3333, 0x4444, 0x5555, 0x6666};

struct Block {
    explicit Block(std::size_t size) : bytes(size) {}
    std::vector<std::byte> bytes;
    Address at() const { return reinterpret_cast<Address>(bytes.data()); }
    void Put(std::size_t offset, const auto& value) { std::memcpy(bytes.data() + offset, &value, sizeof value); }
    template <class T>
    T Get(std::size_t offset) const {
        T value;
        std::memcpy(&value, bytes.data() + offset, sizeof value);
        return value;
    }
};

// A player in the first blow of a row, 30 ms into it, with the game's own window still shut and the left hand named.
struct Scene {
    Block state{0x200}, player{0x5800}, controller{0x7400}, plugin{0x2A00}, pad{0x800}, model{0x300}, matrices{0x30 * 60};
    std::uint64_t events = (1ull << 6) | (1ull << 40);

    Scene() {
        state.Put(0, kTables.combo);
        state.Put(0x98, player.at());
        state.Put(0xA0, controller.at());
        state.Put(0x190, plugin.at());
        controller.Put(0, kTables.controller);
        controller.Put(0x7360, events);
        player.Put(0x5658, controller.at());
        player.Put(0x56E0, pad.at());
        player.Put(0xC8, model.at());
        player.Put(0x774 + 0x27 * 4, 20);
        player.Put(0x774 + 0x2B * 4, 40);
        plugin.Put(0, kTables.plugin);
        plugin.Put(0x28, controller.at());
        plugin.Put(0x1E0, Address{0x1234});  // the attack is there already
        plugin.Put(0x208, .03f);
        plugin.Put(0x278, 0x27);
        for (int i = 0; i < 10; ++i) plugin.Put(0x488 + 8 * i, ~0ull);
        model.Put(0x230, 1u);
        model.Put(0x110 + 0xB0, std::array{matrices.at(), matrices.at() + matrices.bytes.size()});
        Joint(20, {-.2f, .5f, 1.3f});
        Joint(40, {.2f, .7f, 1.4f});
        pad.Put(0, kTables.pad);
        pad.Put(0x300, kTables.enemies);
        for (int i = 0; i < 10; ++i) pad.Put(0x618 + 8 * i, ~0ull);
    }
    void Joint(int index, core::Vec3 at) {
        matrices.Put(index * 0x30, std::array{1.f, 0.f, 0.f, at.x, 0.f, 1.f, 0.f, at.y, 0.f, 0.f, 1.f, at.z});
    }
    void Enemy(int index, std::uint64_t handle, std::uint32_t flags, std::array<double, 3> place) {
        pad.Put(0x618 + 8 * index, handle);
        pad.Put(0x690 + 4 * index, flags);
        pad.Put(0x388 + 0x40 * index, place);
        if (pad.Get<std::uint32_t>(0x608) <= static_cast<std::uint32_t>(index)) pad.Put(0x608, static_cast<std::uint32_t>(index + 1));
    }
    std::optional<decima::FistWindow> Open(std::size_t side, core::Vec3 fist, Refusal expected) {
        auto why = Refusal::None;
        const auto whole = std::array{controller.bytes, plugin.bytes};
        auto window = decima::FistWindow::Open(state.bytes.data(), player.at(), side, fist, kTables, why);
        Check(why == expected && window.has_value() == (expected == Refusal::None), "the expected answer");
        if (!window) Check(whole == std::array{controller.bytes, plugin.bytes}, "a refusal changes nothing");
        return window;
    }
    std::uint64_t Events() const { return controller.Get<std::uint64_t>(0x7360); }
    float Age() const { return plugin.Get<float>(0x208); }
    int Limb() const { return plugin.Get<int>(0x278); }
};
constexpr core::Vec3 kLeft{-.2f, .58f, 1.33f}, kRight{.2f, .78f, 1.43f};  // the knuckles, eight centimetres past each wrist

void Opens() {
    Scene s;
    auto window = s.Open(1, kRight, Refusal::None);
    Check(s.Events() == (s.events | 1ull << 8), "the hit window is open, and no other word of the animation changed");
    Check(s.Age() > .05f && s.Age() < .0501f, "the game's test of the blow's age passes");
    Check(s.Limb() == 0x2B, "the sphere goes to the hand that punches");
    window->Close();
    Check(s.Events() == s.events && s.Age() == .03f && s.Limb() == 0x27, "all of it goes back after the update");

    Scene left;
    left.plugin.Put(0x278, 0x16);  // the game's own blow is a kick
    window = left.Open(0, kLeft, Refusal::None);
    Check(left.Limb() == 0x27, "the left hand too");
    window->Close();
    Check(left.Limb() == 0x16, "and the kick is the game's again");

    Scene game;
    game.controller.Put(0x7360, game.events | 1ull << 8);
    game.plugin.Put(0x208, .4f);
    game.plugin.Put(0x278, 0x2B);
    window = game.Open(1, kRight, Refusal::None);
    window->Close();
    Check(game.Events() == (game.events | 1ull << 8) && game.Age() == .4f && game.Limb() == 0x2B, "the game's own window stays open");

    Scene first;
    first.plugin.Put(0x1E0, Address{0});
    window = first.Open(1, kRight, Refusal::None);
    Check(first.Limb() == 0x27, "while there is no attack the game names the limb itself");
    first.plugin.Put(0x278, 0x16);
    window->Close();
    Check(first.Limb() == 0x16, "and what it named stays");

    Scene gloved;  // the glove's combo is another state with the same fields
    gloved.state.Put(0, kTables.glove);
    window = gloved.Open(1, kRight, Refusal::None);
    Check(gloved.Limb() == 0x2B, "a blow with a power glove opens at the fist too");
    window->Close();
    auto why = Refusal::None;
    auto tables = kTables;
    tables.glove = 0;
    Check(!decima::FistWindow::Open(gloved.state.bytes.data(), gloved.player.at(), 1, kRight, tables, why) && why == Refusal::State,
          "but not where the game's glove is not as this build has it");
    gloved.state.Put(0, Address{0});
    Check(!decima::FistWindow::Open(gloved.state.bytes.data(), gloved.player.at(), 1, kRight, tables, why), "and an empty state is none");

    // The update itself begins the next blow: its fresh values must not be overwritten with the old ones.
    Scene next;
    window = next.Open(1, kRight, Refusal::None);
    next.plugin.Put(0x208, 0.f);
    next.plugin.Put(0x278, 0x1A);
    next.controller.Put(0x7360, next.Events() | 1ull << 11);
    window->Close();
    Check(next.Age() == 0 && next.Limb() == 0x1A && next.Events() == (next.events | 1ull << 11), "what the game wrote meanwhile stays");
    window->Close();
    Check(next.Events() == (next.events | 1ull << 11), "closing twice is closing once");
}

void Refuses() {
    const auto broken = [](Refusal why, auto&& change) {
        Scene s;
        change(s);
        s.Open(1, kRight, why);
    };
    broken(Refusal::State, [](Scene& s) { s.state.Put(0, Address{7}); });               // another kind of state
    broken(Refusal::State, [](Scene& s) { s.state.Put(0x98, Address{0x9999}); });       // somebody else's blow
    broken(Refusal::State, [](Scene& s) { s.controller.Put(0, Address{7}); });
    broken(Refusal::State, [](Scene& s) { s.player.Put(0x5658, Address{0x9999}); });
    broken(Refusal::State, [](Scene& s) { s.plugin.Put(0, Address{7}); });
    broken(Refusal::State, [](Scene& s) { s.plugin.Put(0x28, Address{0x9999}); });
    broken(Refusal::State, [](Scene& s) { s.state.Put(0x190, Address{8}); });           // memory that cannot be read
    broken(Refusal::Step, [](Scene& s) { s.plugin.Put(0x1D0, std::uint8_t{1}); });      // the next blow is chosen, not begun
    broken(Refusal::Step, [](Scene& s) { s.plugin.Put(0x1D0, std::array<std::uint8_t, 4>{9, 0, 0, 9}); });
    broken(Refusal::Step, [](Scene& s) { s.plugin.Put(0x208, std::numeric_limits<float>::quiet_NaN()); });
    broken(Refusal::Step, [](Scene& s) { s.plugin.Put(0x208, -1.f); });
    broken(Refusal::Joint, [](Scene& s) { s.player.Put(0x5660, Address{1}); });         // the pose is being made
    broken(Refusal::Joint, [](Scene& s) { s.player.Put(0xC8, Address{0}); });
    broken(Refusal::Joint, [](Scene& s) { s.model.Put(0x230, 2u); });
    broken(Refusal::Joint, [](Scene& s) { s.player.Put(0x774 + 0x2B * 4, -1); });
    broken(Refusal::Joint, [](Scene& s) { s.player.Put(0x774 + 0x2B * 4, 60); });       // one past the last joint
    broken(Refusal::Joint, [](Scene& s) { s.Joint(40, {std::numeric_limits<float>::infinity(), 0, 0}); });
    broken(Refusal::Away, [](Scene& s) { s.Joint(40, {.2f, .1f, 1.0f}); });             // the animation has the hand, not the player
    Scene s;
    s.Open(1, kLeft, Refusal::Away);
    s.Open(1, {std::numeric_limits<float>::quiet_NaN(), 0, 0}, Refusal::Away);
    s.Open(2, kRight, Refusal::State);
    auto why = Refusal::None;
    Check(!decima::FistWindow::Open(nullptr, s.player.at(), 1, kRight, kTables, why) &&
              !decima::FistWindow::Open(s.state.bytes.data(), 0, 1, kRight, kTables, why), "no state and no player");
}

void Targets() {
    Scene s;
    const auto read = [&] { return decima::ReadMeleeTargets(s.player.at(), kTables); };
    Check(read() && read()->count == 0, "an empty list is read as empty");
    s.Enemy(0, 0x10, 0x400, {100, 200, 30});
    s.Enemy(1, 0x11, 0x400 | 0x800, {101, 200, 30});  // the game leaves this one out
    s.Enemy(2, 0x12, 0x20, {102, 200, 30});           // near, and nobody to strike
    s.Enemy(3, ~0ull, 0x400, {103, 200, 30});         // an empty place in the list
    s.Enemy(4, 0x14, 0x1000 | 0x80, {104, 200, 30});  // one on the ground, whose height is apart
    s.pad.Put(0x6B8 + 4 * 4, 31.5f);
    s.Enemy(5, 0x15, 0x400, {std::numeric_limits<double>::quiet_NaN(), 200, 30});
    const auto targets = read();
    Check(targets && targets->count == 2 && targets->at[0] == std::array{100., 200., 30.} && targets->at[1] == std::array{104., 200., 31.5},
          "only those the game itself would hit");
    Check(targets->who[0] == 0x10 && targets->who[1] == 0x14, "each with its own handle");
    s.pad.Put(0x608, 10u);
    Check(read().has_value(), "a full list");
    s.pad.Put(0x608, 11u);
    Check(!read(), "a count that this build cannot have");
    s.pad.Put(0x608, 1u);
    s.pad.Put(0x300, Address{7});
    Check(!read(), "another kind of list");
    s.pad.Put(0x300, kTables.enemies);
    s.pad.Put(0, Address{7});
    Check(!read() && !decima::ReadMeleeTargets(0, kTables), "another pad, and no player");
}

void Hits() {
    Scene s;
    const auto read = [&] { return decima::ReadBlow(s.state.bytes.data(), s.player.at(), kTables); };
    const auto before = read();
    Check(before && before->hand == 0u && !decima::NewHits(before->hits, before->hits), "nobody hit yet");
    s.plugin.Put(0x488, std::uint64_t{0x10});
    s.plugin.Put(0x490, std::uint64_t{0x11});
    s.plugin.Put(0x278, 0x2B);
    auto after = read();
    Check(after->hand == 1u && decima::NewHits(before->hits, after->hits) == 2, "two hit by the right hand");
    s.plugin.Put(0x278, 0x1A);
    Check(!read()->hand, "a foot is no hand");
    s.plugin.Put(0x1D0, std::uint8_t{3});
    s.plugin.Put(0x1D3, std::uint8_t{2});
    s.plugin.Put(0x208, .4f);
    after = read();
    Check(after->wanted == 3 && after->step == 2 && after->age == .4f, "agreed to the next, with this one's animation still on");
    const auto last = after->hits;
    s.plugin.Put(0x488, ~0ull);
    s.plugin.Put(0x490, ~0ull);
    Check(!decima::NewHits(last, read()->hits), "a new blow empties the list, and that is no hit");
    Check(!decima::ReadBlow(s.state.bytes.data(), s.player.at() + 8, kTables), "another player's blow");
}

void Again() {
    Scene s;
    const auto begin = [&] { return decima::BlowAgain::Begin(s.state.bytes.data(), s.player.at(), kTables); };
    const auto step = [&] { return s.plugin.Get<std::uint8_t>(0x1D3); };
    s.plugin.Put(0x1D0, std::array<std::uint8_t, 4>{2, 0, 4, 2});
    Check(decima::ReadBlow(s.state.bytes.data(), s.player.at(), kTables)->waits, "the animation lets no next blow follow yet");
    auto again = begin();
    Check(again && step() == 0xFF, "the game's update has to ask the animation which blow it is");
    s.plugin.Put(0x1D3, std::uint8_t{2});  // it still is that one, so the update has begun it afresh
    Check(again->End() && step() == 2, "and that is the blow once more");
    again = begin();
    s.plugin.Put(0x1D3, std::uint8_t{0});  // the animation says none any more
    Check(!again->End() && step() == 2, "where it is over, the blow is as it was");
    again = begin();
    Check(!again->End() && step() == 2, "and so it is after an update that did nothing");
    again = begin();
    s.plugin.Put(0x1D0, std::array<std::uint8_t, 4>{3, 0, 4, 0});
    Check(!again->End() && step() == 0, "an update that went on to another blow by itself has the last word");
    s.plugin.Put(0x1D0, std::array<std::uint8_t, 4>{2, 0, 4, 2});
    s.controller.Put(0x7360, s.events | 1ull << 11);
    Check(!begin() && step() == 2 && !decima::ReadBlow(s.state.bytes.data(), s.player.at(), kTables)->waits, "where the next may follow it does");
    s.controller.Put(0x7360, s.events & ~(1ull << 6));
    Check(!begin() && step() == 2, "either way");
    again = decima::BlowAgain::Begin(s.state.bytes.data(), s.player.at(), kTables, true);
    Check(again && step() == 0xFF, "unless every fist has the blow that is on");
    s.plugin.Put(0x1D3, std::uint8_t{2});
    Check(again->End(), "and it begins afresh like any other");
    s.controller.Put(0x7360, s.events);
    s.plugin.Put(0x1D0, std::uint8_t{3});
    Check(!begin() && step() == 2, "never while the next one is on its way");
    s.plugin.Put(0x1D0, std::uint8_t{2});
    const auto ends = [&](std::uint32_t events) {
        s.controller.Put(0x7370, events);
        return decima::ReadBlow(s.state.bytes.data(), s.player.at(), kTables)->ends;
    };
    Check(!ends(~(1u << 27)) && ends(1u << 27), "the animation says in one bit that it is over");
    const auto aged = [&](float seconds) {
        decima::SetBlowAge(s.state.bytes.data(), s.player.at(), kTables, seconds);
        return s.plugin.Get<float>(0x208);
    };
    Check(aged(.75f) == .75f && aged(decima::kBlowOver) > 5 && aged(1) == 1 && aged(-1) == 1, "and the blow can have its true age back");
    s.state.Put(0x98, Address{0x9999});
    Check(!begin() && step() == 2 && !decima::BlowAgain::Begin(s.state.bytes.data(), s.player.at(), kTables, true), "nor somebody else's");
    Check(aged(2) == 1, "whose age is not touched either");
}

// The update of a blow that the game has not begun: from the plugin's own state, once, and what it says to the rest of the game is undone.
void Press();
int g_updates = 0, g_rows = 0;
bool g_glove = false;
bool Works(const void*) { return g_glove; }
void Lent() {
    static std::array<Address, 40> bare{}, glove{}, fights{};
    constexpr auto update = +[](void* state, float seconds) {
        g_updates += seconds == 0;
        Address owner = 0, holder = 0;
        std::memcpy(&owner, static_cast<std::byte*>(state) + 0x90, 8);
        std::memcpy(&holder, reinterpret_cast<std::byte*>(owner) + 0x2A8, 8);
        *reinterpret_cast<std::uint32_t*>(holder + 0x5D0) |= 7u << 24;
    };
    static std::byte* move = nullptr;
    constexpr auto other = +[](void*, float) { g_updates += *move == std::byte{10} ? 100 : 10'000; };
    bare[16] = reinterpret_cast<Address>(update), glove[16] = reinterpret_cast<Address>(other), fights[3] = reinterpret_cast<Address>(&Press);
    auto tables = kTables;
    tables.combo = reinterpret_cast<Address>(bare.data()), tables.glove = reinterpret_cast<Address>(glove.data()), tables.plugin = reinterpret_cast<Address>(fights.data());
    Check(decima::IsFightUpdate(&Press, tables) && !decima::IsFightUpdate(&Lent, tables) && !decima::IsFightUpdate(nullptr, tables), "the plugin's update is the one its table names");
    Scene s;
    Block owner{0x300}, holder{0x600};
    owner.Put(0x2A8, holder.at());
    s.plugin.Put(0, tables.plugin);
    for (const auto& [at, table] : {std::pair{std::size_t{0x690}, tables.combo}, {std::size_t{0x1680}, tables.glove}}) {
        s.plugin.Put(at, table);
        s.plugin.Put(at + 0x90, owner.at());
        s.plugin.Put(at + 0x98, s.player.at());
        s.plugin.Put(at + 0xA0, s.controller.at());
        s.plugin.Put(at + 0x190, s.plugin.at());
    }
    s.plugin.Put(0x1D0, std::array<std::uint8_t, 4>{3, 0, 4, 2});
    holder.Put(0x5D0, 1u << 25 | 5u);
    const auto begin = [&](decima::RowBegin* row = nullptr, decima::GloveBlow* worn = &Works) {
        return decima::LentBlow::Begin(s.plugin.bytes.data(), s.player.at(), tables, worn, row);
    };
    Check(!begin() && s.plugin.Get<std::uint8_t>(0x1D0) == 3, "none before a row of his has begun: the blow would read from nowhere");
    // In the headset session S008 three of five punches of somebody who was hit came before his first blow after a load.
    constexpr auto idle = +[](void*, void*, std::uint8_t, std::uint8_t) { ++g_rows; };
    Check(!begin(idle) && g_rows == 1 && s.plugin.Get<std::uint8_t>(0x1D0) == 3, "nor where the game's own beginning of a row does not say whose it is");
    constexpr auto row = +[](void* at, void* player, std::uint8_t last, std::uint8_t step) {
        g_rows += last == 0 && step == 0 ? 10 : 1000;
        std::memcpy(static_cast<std::byte*>(at) + 0x2B0, &player, 8);
    };
    auto lent = begin(row);
    Check(lent && g_rows == 11 && s.plugin.Get<Address>(0x480) == s.player.at(), "the first punch after a load has one too: the row begins as the game begins it");
    lent = begin(row);
    Check(lent && g_rows == 11, "and only once");
    Check(lent && s.plugin.Get<std::uint8_t>(0x1D0) == 0 && s.plugin.Get<std::uint8_t>(0x1D3) == 0, "it is the first of a row");
    lent->Run();
    Check(g_updates == 1 && holder.Get<std::uint32_t>(0x5D0) == (1u << 26 | 1u << 25 | 5u), "it ran once, and the game does not take a blow for on. Nothing else is undone");
    move = &s.plugin.bytes[0x118];
    s.plugin.Put(0x118, std::uint8_t{7});
    g_glove = true;
    begin()->Run();
    Check(g_updates == 101 && s.plugin.Get<std::uint8_t>(0x118) == 7, "with a power glove that works it is one of the glove, which the game takes for the glove's own only while it runs");
    s.plugin.Put(0x1D0, std::array<std::uint8_t, 4>{3, 0, 4, 2});
    s.plugin.Put(0x1680 + 0x98, Address{0x9999});
    Check(!begin() && s.plugin.Get<std::uint8_t>(0x1D0) == 3, "and none where the glove's state is not his");
    s.plugin.Put(0x1680 + 0x98, s.player.at());
    auto bare_only = tables;
    bare_only.glove = 0;
    Check(!decima::LentBlow::Begin(s.plugin.bytes.data(), s.player.at(), bare_only, &Works, row), "nor where the glove is not as this build has it");
    g_glove = false;
    // What it has made goes with the beginning of a row, once.
    const auto end = [&](decima::RowBegin* with, Address made = 0x1234) { return decima::LentBlow::End(s.plugin.bytes.data(), s.player.at(), tables, with, made); };
    s.plugin.Put(0x1E0, Address{0x1234});
    Check(decima::LentBlow::Made(s.plugin.bytes.data()) == 0x1234 && !decima::LentBlow::Made(nullptr), "what the update has made");
    Check(end(row, 0x5678) && end(row, 0) && g_rows == 11, "a later attack is not its, and stays");
    Check(!end(nullptr) && g_rows == 11, "nothing without the game's own way to do it");
    s.plugin.Put(0x8, std::uint8_t{1});
    Check(!end(row) && g_rows == 11, "nor while the game is in a move of its own, whose attack it may be");
    s.plugin.Put(0x8, std::uint8_t{0});
    Check(end(row) && g_rows == 21, "its attack goes as the next row of the game would have it go");
    s.plugin.Put(0x1E0, Address{0});
    Check(end(row) && g_rows == 21, "and where there is none nothing is done");
    s.plugin.Put(0x1D0, std::array<std::uint8_t, 4>{3, 0, 4, 2});
    Check(!begin(row, nullptr) && s.plugin.Get<std::uint8_t>(0x1D0) == 3, "nor where nobody can say whether he wears one");
    s.plugin.Put(0x8, std::uint8_t{1});
    Check(!begin() && s.plugin.Get<std::uint8_t>(0x1D0) == 3, "none while the game is in a move of its own");
    s.plugin.Put(0x8, std::uint8_t{0});
    Check(!decima::LentBlow::Begin(s.plugin.bytes.data(), s.player.at() + 8, tables, &Works, row) && !decima::LentBlow::Begin(nullptr, s.player.at(), tables, &Works, row), "nor for another player");
    s.plugin.Put(0x690 + 0xA0, Address{0x9999});
    Check(!begin(), "nor with a state that is not ready");
    s.plugin.Put(0x690 + 0xA0, s.controller.at());
    owner.Put(0x2A8, Address{0});
    Check(!begin(), "nor where it could not be undone");
    using Window = decima::FistWindow;
    Check(Window::Posed(s.player.at(), 0, {-.2f, .5f, 1.4f}) && !Window::Posed(s.player.at(), 0, {.2f, .7f, 1.4f}) && Window::Posed(s.player.at(), 1, {.2f, .7f, 1.4f}), "a hand is posed at the fist or not");
    s.player.Put(0x5660, Address{0x10});
    Check(!Window::Posed(s.player.at(), 1, {.2f, .7f, 1.4f}) && !Window::Posed(s.player.at(), 2, {}), "while the pose is being made nobody knows");
}

void Press() {
    Scene s;
    const auto after = [&](float pressed) {
        s.plugin.Put(0x297C, pressed);
        decima::SpendPress(s.state.bytes.data(), s.player.at(), kTables);
        return s.plugin.Get<float>(0x297C);
    };
    Check(after(0) == 0, "one that is up stays as it is");
    s.controller.Put(0x288, 1u << 29);
    Check(after(.05f) == .2f, "a button that has given its blow is too old for the next");
    Check(after(0) == .2f, "also before the game has counted how long it is down");
    Check(after(.35f) == .35f, "one that was held for longer stays as it is");
    s.state.Put(0x98, Address{0x9999});
    Check(after(.05f) == .05f, "nor is somebody else's touched");
}

void GoesOn() {
    Scene s;
    const auto to = [&](std::uint8_t step) {
        s.player.Put(0x3760, std::uint8_t{1});
        decima::RowTo(s.state.bytes.data(), s.player.at(), kTables, step);
        return std::array{int{s.plugin.Get<std::uint8_t>(0x1D0)}, static_cast<int>(s.player.Get<float>(0x3770)), int{s.player.Get<std::uint8_t>(0x3760)}};
    };
    s.plugin.Put(0x1D0, std::array<std::uint8_t, 4>{0, 0, 3, 0});
    Check(decima::ReadBlow(s.state.bytes.data(), s.player.at(), kTables)->last == 3, "how far the row goes");
    Check(to(2) == std::array{2, 2, 5} && s.plugin.Get<std::uint8_t>(0x1D3) == 0, "the kick is agreed to, and its animation asked for");
    Check(to(2) == std::array{2, 2, 1}, "once");
    Check(to(0) == std::array{0, 0, 5} && to(9) == std::array{0, 0, 1}, "it can be taken back, and there is no blow beyond the row");
    s.state.Put(0x98, Address{0x9999});
    Check(to(1) == std::array{0, 0, 1}, "nor any for somebody else");
}

}  // namespace

int main() {
    Press();
    Again();
    GoesOn();
    Lent();
    Opens();
    Refuses();
    Targets();
    Hits();
    Check(!decima::ResolveMeleeTables(nullptr, nullptr, nullptr), "this program has none of the game's functions");
}
