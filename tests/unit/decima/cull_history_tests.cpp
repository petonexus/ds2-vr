#include "decima/cull_history.h"

#include <array>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <vector>

namespace {
using namespace decima::cull;

void Check(bool ok, const char* why) {
    if (ok) return;
    std::fprintf(stderr, "cull history: %s\n", why);
    std::exit(1);
}

template <class T>
T Get(const void* base, std::size_t offset) {
    T value;
    std::memcpy(&value, static_cast<const std::byte*>(base) + offset, sizeof value);
    return value;
}
template <class T>
void Put(void* base, std::size_t offset, const T& value) {
    std::memcpy(static_cast<std::byte*>(base) + offset, &value, sizeof value);
}

// What the mod saw in the game on 2026-12-18 before the second view's cull work (run S033).
Seen TheGameBefore() {
    Seen seen;
    seen.header = 0x00FF0000;
    seen.generation = 0x114;
    seen.token = Token(0x114);
    seen.first_buffer = 0x24C3E2AB180;
    seen.first_cells = 0x15900000155;
    seen.first_history = 0x24C6EB10600;
    return seen;
}
Built TheGameAfter() {
    Built built;
    built.header = 0x00FF0001;
    built.token = Token(0x114);
    built.buffer = built.system_buffer = 0x24C3E2AB180;
    built.cells = 0x15500000155;
    built.system_cells = 341;
    built.history = 0x24C59DA9000;
    return built;
}

void ReadyOnlyInTheState() {
    Check(Ready(TheGameBefore()), "the state seen in the game is ready");
    const auto not_ready = [](auto change) {
        auto seen = TheGameBefore();
        change(seen);
        return !Ready(seen);
    };
    Check(not_ready([](Seen& s) { s.header |= kHistoryBit; }), "not with the bit already set");
    Check(not_ready([](Seen& s) { s.token = 0; }), "not when the state is not fresh");
    Check(not_ready([](Seen& s) { s.token = Token(0x113); }), "not when the token is of another generation");
    Check(not_ready([](Seen& s) { s.token = s.generation; }), "not when the token lacks the bit that says the state is fresh");
    Check(not_ready([](Seen& s) { s.buffer = 1; }), "not when the second view has its buffer");
    Check(not_ready([](Seen& s) { s.cells = 1; }), "nor its cells");
    Check(not_ready([](Seen& s) { s.history = 1; }), "nor its array");
    Check(not_ready([](Seen& s) { s.first_buffer = 0; }), "not when the first view has no buffer");
    Check(not_ready([](Seen& s) { s.first_cells = 0; }), "nor cells");
    Check(not_ready([](Seen& s) { s.first_history = 0; }), "nor array");
}

void AsExpectedOnlyWhenTheGameDidIt() {
    const auto seen = TheGameBefore();
    Check(AsExpected(seen, TheGameAfter()), "the state seen after is as expected");
    const auto surprise = [&](auto change) {
        auto built = TheGameAfter();
        change(built);
        return !AsExpected(seen, built);
    };
    Check(surprise([](Built& b) { b.header &= ~kHistoryBit; }), "the bit must still be set");
    Check(surprise([](Built& b) { b.token = 0; }), "the token must be back");
    Check(surprise([](Built& b) { b.buffer = 0; b.system_buffer = 0; }), "there must be a buffer");
    Check(surprise([](Built& b) { b.buffer = 0x1000; }), "and it the cull system's");
    Check(surprise([](Built& b) { b.system_cells = 340; }), "the cells must be the cull system's");
    Check(surprise([](Built& b) { b.cells = 0x15400000154; b.system_cells = 340; }), "and the first view's");
    Check(surprise([](Built& b) { b.history = 0; }), "the array must exist");
    Check(surprise([](Built& b) { b.cells = 0x4000000155; }), "the count must fit in the array");
    Check(surprise([&](Built& b) { b.history = seen.first_history; }), "the eyes cannot share a history array");
}

// The renderer as far as the mod looks: its table with a getter in slot 20, the objects of two views, and a cull system and
// a state for each view.
struct Game {
    std::vector<std::byte> renderer = std::vector<std::byte>(kContextsInRenderer + 2 * kViewStride + 0x1000);
    std::array<const void*, 21> table{};
    int getter = 0;  // stands for the game's function: only its place matters
    std::vector<std::byte> system = std::vector<std::byte>(0x200), first = std::vector<std::byte>(0x400), second = std::vector<std::byte>(0x400);

    Game() {
        table[20] = &getter;
        Put(renderer.data(), 0, static_cast<const void*>(table.data()));
        Put(system.data(), kSystemGeneration, std::uint64_t{0x114});
        Put(system.data(), kSystemBuffer, std::uint64_t{0x24C3E2AB180});
        Put(system.data(), kSystemCells, std::int32_t{341});
        Put(first.data(), kStateToken, Token(0x114));
        Put(first.data(), kStateBuffer, std::uint64_t{0x24C3E2AB180});
        Put(first.data(), kStateCells, std::uint64_t{0x15900000155});
        Put(first.data(), kStateHistory, std::uint64_t{0x24C6EB10600});
        Put(second.data(), kStateToken, Token(0x114));
        Put(header(1), kHeaderFlags, std::uint32_t{0x00FF0000});
        Put(header(0), kHeaderFlags, std::uint32_t{0x00FF0001});
    }
    const std::byte* base() const { return renderer.data(); }
    const std::byte* object(int view) const { return base() + kCullObject + view * kViewStride; }
    void* header(int view) { return renderer.data() + kHeader + view * kViewStride; }
    // The first view's work runs, so that the mod knows its state.
    void FirstRuns(SecondViewHistory& history) { history.Before(base(), system.data(), object(0), first.data(), header(0)); }
    // What the game's refresh does for a view that is told to keep the history.
    void Refresh() {
        if (!(Get<std::uint32_t>(header(1), kHeaderFlags) & kHistoryBit)) return;
        Put(second.data(), kStateToken, Token(0x114));
        Put(second.data(), kStateBuffer, Get<std::uint64_t>(system.data(), kSystemBuffer));
        Put(second.data(), kStateCells, std::uint64_t{0x15500000155});
        Put(second.data(), kStateHistory, std::uint64_t{0x24C59DA9000});
    }
};

void WritesOnceAndOnlyTheTwoThings() {
    Game game;
    SecondViewHistory history;
    Check(!history.Before(game.base(), game.system.data(), game.object(1), game.second.data(), game.header(1)), "the first view's state is not known yet");
    game.FirstRuns(history);
    const auto before = game.renderer;
    const auto state_before = game.second, system_before = game.system, first_before = game.first;
    const auto seen = history.Before(game.base(), game.system.data(), game.object(1), game.second.data(), game.header(1));
    Check(seen && Ready(*seen), "it acts in the state seen");
    Check(Get<std::uint32_t>(game.header(1), kHeaderFlags) == 0x00FF0001, "it sets bit 0 of the second header and nothing else of it");
    Check(Get<std::uint64_t>(game.second.data(), kStateToken) == 0, "it clears the second view's token");
    auto expected_state = state_before;
    Put(expected_state.data(), kStateToken, std::uint64_t{0});
    Check(game.second == expected_state, "and nothing else of that state");
    auto expected_renderer = before;
    Put(expected_renderer.data(), kHeader + kViewStride + kHeaderFlags, std::uint32_t{0x00FF0001});
    Check(game.renderer == expected_renderer && game.system == system_before && game.first == first_before, "nothing else is written");
    game.Refresh();
    Check(history.After(*seen, game.system.data(), game.second.data(), game.header(1)) && !history.Stopped(), "the game did it, all is well");
    // The game takes the bit away again by itself (seen); the arrays stay. Then the mod does nothing more.
    Put(game.header(1), kHeaderFlags, std::uint32_t{0x00FF0000});
    const auto settled = game.renderer, settled_state = game.second;
    Check(!history.Before(game.base(), game.system.data(), game.object(1), game.second.data(), game.header(1)), "once the arrays exist it does nothing");
    Check(game.renderer == settled && game.second == settled_state, "and writes nothing");
}

void OnlyTheSecondViewOfTheRenderer() {
    Game game;
    SecondViewHistory history;
    game.FirstRuns(history);
    Put(game.header(0), kHeaderFlags, std::uint32_t{0x00FF0000});  // so that only where the header lies keeps the mod from writing
    const auto before = game.renderer;
    Check(!history.Before(game.base(), game.system.data(), game.object(0), game.first.data(), game.header(0)), "the first view is left alone");
    Check(!history.Before(game.base(), game.system.data(), game.object(1), game.second.data(), game.header(0)), "a header that is not the second view's");
    Check(!history.Before(game.base(), game.system.data(), game.object(1) + 16, game.second.data(), game.header(1)), "an object that is not the second view's");
    Check(!history.Before(nullptr, game.system.data(), game.object(1), game.second.data(), game.header(1)), "no renderer, no write");
    Check(!history.Before(game.base(), nullptr, game.object(1), game.second.data(), game.header(1)), "no cull system");
    Check(!history.Before(game.base(), game.system.data(), game.object(1), nullptr, game.header(1)), "no state");
    Check(game.renderer == before, "nothing is written for any of them");

    Game other;  // the first view's state belongs to another renderer: it must not be trusted
    SecondViewHistory confused;
    other.FirstRuns(confused);
    Check(!confused.Before(game.base(), game.system.data(), game.object(1), game.second.data(), game.header(1)), "the first view's state is of another renderer");
}

void NotWhenTheStateIsNotThere() {
    Game game;
    SecondViewHistory history;
    game.FirstRuns(history);
    Put(game.second.data(), kStateHistory, std::uint64_t{1});  // the second view has an array already
    const auto before = game.renderer;
    Check(!history.Before(game.base(), game.system.data(), game.object(1), game.second.data(), game.header(1)) && game.renderer == before, "an existing array is not made again");
    Put(game.second.data(), kStateHistory, std::uint64_t{0});
    Put(game.first.data(), kStateHistory, std::uint64_t{0});  // the first view has none to be like
    Check(!history.Before(game.base(), game.system.data(), game.object(1), game.second.data(), game.header(1)) && game.renderer == before, "nor without the first view's");
}

void SceneChange() {
    Game game;
    SecondViewHistory history;
    auto* state = game.second.data();
    auto* header = game.header(1);
    const auto ask = [&] { return history.Before(game.base(), game.system.data(), game.object(1), state, header); };
    const auto old = std::uint64_t{0x24C59DA8000};
    Put(state, kStateBuffer, std::uint64_t{0x24C3E2AB180});
    Put(state, kStateCells, std::uint64_t{0x4000000040});  // 64 groups from the previous scene, as in run S079
    Put(state, kStateHistory, old);
    const auto prior = game.second;
    Check(!ask() && game.second == prior, "keep the old history until the first view is known");
    game.FirstRuns(history);
    Put(game.first.data(), kStateCells, std::uint64_t{0x4000000040});
    Check(!ask() && game.second == prior, "wait for the first view to pick up this scene's group count");
    Put(game.first.data(), kStateCells, std::uint64_t{0x15900000155});
    Put(game.system.data(), kSystemBuffer, std::uint64_t{0});
    Check(!ask() && game.second == prior, "do not drop a reference while the system has no buffer");
    Put(game.system.data(), kSystemBuffer, std::uint64_t{0x24C3E2AB180});
    Put(state, kStateCells, std::uint64_t{0x3f00000040});
    const auto malformed = game.second;
    Check(!ask() && game.second == malformed, "never hand the game an old array whose count exceeds its capacity");
    Put(state, kStateCells, std::uint64_t{0x4000000040});
    const auto seen = ask();
    auto expected = prior;
    Put(expected.data(), kStateToken, std::uint64_t{0});
    Check(seen && game.second == expected && (Get<std::uint32_t>(header, kHeaderFlags) & kHistoryBit),
          "ask for a refresh without losing the old buffer reference, count, capacity or pointer the game needs");
    game.Refresh();
    Check(history.After(*seen, game.system.data(), state, header), "the new history is checked");
    Put(header, kHeaderFlags, std::uint32_t{0x00FF0000});
    Put(state, kStateCells, std::uint64_t{0x15900000155});  // high word may be larger, as in the first view
    const auto settled = game.second;
    Check(!ask() && game.second == settled, "spare space is not a scene change");

    Put(state, kStateBuffer, std::uint64_t{0x24C3E2AA180});
    const auto stale = game.second;
    const auto again = ask();
    Check(again && Get<std::uint64_t>(state, kStateHistory) == Get<std::uint64_t>(stale.data(), kStateHistory),
          "a buffer change matters even with the same group count and does not orphan the old array");
    Check(!history.After(*again, game.system.data(), state, header) && game.second == stale && history.Stopped(),
          "a skipped refresh restores the original state");
    Check(!ask() && game.second == stale, "a stopped hook cannot discard a stale history");
}

void ASurpriseStopsItForGood() {
    Game game;
    SecondViewHistory history;
    game.FirstRuns(history);
    const auto seen = history.Before(game.base(), game.system.data(), game.object(1), game.second.data(), game.header(1));
    Check(seen.has_value(), "it wrote");
    // The game did not make the array: the bit must go back and the mod never writes again.
    Check(!history.After(*seen, game.system.data(), game.second.data(), game.header(1)), "a missing array is a surprise");
    Check(Get<std::uint32_t>(game.header(1), kHeaderFlags) == 0x00FF0000, "the bit is put back as it was");
    Check(Get<std::uint64_t>(game.second.data(), kStateToken) == seen->token, "and the token the game had, which it did not refresh");
    Check(history.Stopped(), "it is stopped");
    Put(game.second.data(), kStateToken, Token(0x114));
    const auto before = game.renderer;
    Check(!history.Before(game.base(), game.system.data(), game.object(1), game.second.data(), game.header(1)) && game.renderer == before, "and it never writes again");
    game.FirstRuns(history);
    Check(!history.Before(game.base(), game.system.data(), game.object(1), game.second.data(), game.header(1)) && game.renderer == before, "not even when the first view runs again");
    history.Reset();  // the mod stopped and starts again
    Put(game.second.data(), kStateToken, Token(0x114));
    game.FirstRuns(history);
    Check(history.Before(game.base(), game.system.data(), game.object(1), game.second.data(), game.header(1)).has_value(), "after a new start it may try once more");

    Game other;  // a read that fails is a surprise too
    SecondViewHistory unreadable;
    other.FirstRuns(unreadable);
    const auto asked = unreadable.Before(other.base(), other.system.data(), other.object(1), other.second.data(), other.header(1));
    other.Refresh();
    Check(asked && !unreadable.After(*asked, nullptr, other.second.data(), other.header(1)) && unreadable.Stopped(), "a cull system that cannot be read stops it");
    Check(Get<std::uint32_t>(other.header(1), kHeaderFlags) == 0x00FF0000, "with the bit put back");
}

void HistoryAlreadyEnabled() {
    Game game;
    SecondViewHistory history;
    game.FirstRuns(history);
    auto* state = game.second.data();
    auto* header = game.header(1);
    const auto ask = [&] { return history.Before(game.base(), game.system.data(), game.object(1), state, header); };
    Put(header, kHeaderFlags, std::uint32_t{0x00FF0001});
    Put(state, kStateBuffer, std::uint64_t{0x24C3E2AB180});
    Put(state, kStateCells, std::uint64_t{0x4000000040});
    Put(state, kStateHistory, std::uint64_t{0x24C59DA8000});
    Put(state, kStateToken, Token(0x113));
    const auto old_token = game.second, renderer = game.renderer;
    Check(!ask() && game.second == old_token && game.renderer == renderer, "the game refreshes a previous token when the bit is set");

    Put(state, kStateToken, Token(0x114));
    auto expected = game.second;
    Put(expected.data(), kStateToken, std::uint64_t{0});
    const auto seen = ask();
    Check(seen && game.second == expected && game.renderer == renderer,
          "with the game's bit set and a stale count, invalidate only an otherwise current token");
    game.Refresh();
    Check(history.After(*seen, game.system.data(), state, header), "the game's existing history was resized");
    const auto settled = game.second;
    Check(!ask() && game.second == settled && game.renderer == renderer, "a matching active history is left alone");

    Put(state, kStateBuffer, std::uint64_t{0x24C3E2AA180});
    const auto prior = game.second;
    const auto again = ask();
    Check(again && !history.After(*again, game.system.data(), state, header) && history.Stopped() &&
              game.second == prior && game.renderer == renderer, "a skipped refresh restores the token and never clears the game's bit");
}

void TheRendererFromAContext() {
    Game game;
    std::vector<std::byte> record(0xA60);
    Put(record.data(), 0x89C, std::int32_t{1});
    for (std::size_t which = 0; which < kContextsOfAView; ++which) {
        const auto* context = game.base() + kContextsInRenderer + kViewStride + which * kContextStride;
        Check(RendererOf(&game.getter, context, record.data()) == game.base(), "the renderer from any context of the second view");
    }
    const auto* context = game.base() + kContextsInRenderer + kViewStride;
    int other = 0;
    Check(!RendererOf(&other, context, record.data()), "not a renderer whose slot 20 is another function");
    Put(record.data(), 0x89C, std::int32_t{0});
    Check(!RendererOf(&game.getter, context, record.data()), "not for the first view's record");
    Put(record.data(), 0x89C, std::int32_t{1});
    Check(!RendererOf(nullptr, context, record.data()) && !RendererOf(&game.getter, nullptr, record.data()) && !RendererOf(&game.getter, context, nullptr), "refuse what is missing");
    Put(game.renderer.data(), 0, static_cast<const void*>(nullptr));
    Check(!RendererOf(&game.getter, context, record.data()), "a renderer without a table");
}

}  // namespace

int main() {
    ReadyOnlyInTheState();
    WritesOnceAndOnlyTheTwoThings();
    OnlyTheSecondViewOfTheRenderer();
    NotWhenTheStateIsNotThere();
    SceneChange();
    AsExpectedOnlyWhenTheGameDidIt();
    ASurpriseStopsItForGood();
    HistoryAlreadyEnabled();
    TheRendererFromAContext();
}
