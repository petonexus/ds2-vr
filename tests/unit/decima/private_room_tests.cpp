// The places of the player's room and what the game marks at them, in a stand-in for the game's memory.
#include "decima/private_room.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <memory>

namespace {

void Check(bool ok, const char* why) {
    if (ok) return;
    std::fprintf(stderr, "private room: %s\n", why);
    std::exit(1);
}

using Address = std::uintptr_t;

template <std::size_t N>
struct Object {
    alignas(8) std::array<std::byte, N> bytes{};
    void Put(std::size_t at, const auto& value) { std::memcpy(bytes.data() + at, &value, sizeof value); }
    Address at() const { return reinterpret_cast<Address>(bytes.data()); }
};

struct Game {
    std::unique_ptr<Object<0x226480>> world = std::make_unique<Object<0x226480>>();
    Object<0xB8> place;
    Object<0x100> parts;
    Object<0x738> marks;
    Address world_at = world->at(), parts_at = parts.at();
    Object<0x58> speech, first;
    Object<0x18> talk;
    Object<0x38> list;
    Address speech_at = speech.at(), list_at = list.at(), talks_at = reinterpret_cast<Address>(&list_at);
    decima::RoomTables tables{reinterpret_cast<Address>(&world_at), reinterpret_cast<Address>(&parts_at), 0x50,
                              reinterpret_cast<Address>(&speech_at), reinterpret_cast<Address>(&talks_at)};

    Game() {
        parts.Put(0x20, marks.at());
        marks.Put(0, tables.marks);
        for (int i = 0; i < 32; ++i) Mark(i, 9, -1, 0);
    }
    // As 0xD8DCF0 begins a place.
    void Begin(std::uint8_t state, int offers = 5) {
        place = {};
        place.Put(0, state);
        place.Put(0x88, offers);
        place.Put(0x90, Address{0x1000});
        place.Put(0xB1, std::uint8_t{1});
        world->Put(0x226470, place.at());
    }
    void Choose(Address offer) { place.Put(0xA8, offer); }
    void Mark(int index, std::uint8_t style, int action, std::uint8_t flags) {
        const std::size_t at = 0x28 + index * 0x38;
        marks.Put(at, style);
        marks.Put(at + 4, action);
        marks.Put(at + 0x10, std::array{index + .25, -2., 3.});
        marks.Put(at + 0x30, flags);
    }
};

void Places() {
    Game game;
    Check(!decima::ReadRoomPlace(game.tables), "outside the room there is no place");
    for (const int state : {0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 11, 13, 14, 15}) {
        game.Begin(static_cast<std::uint8_t>(state));
        Check(decima::ReadRoomPlace(game.tables) == state, "each place where the game waits for a choice");
    }
    for (const int state : {10, 12, 16, 255}) {
        game.Begin(static_cast<std::uint8_t>(state));
        Check(!decima::ReadRoomPlace(game.tables), "a scene, or a place that nobody knows, is none");
    }
    Check(!decima::ReadRoomFields(Game{}.tables), "and nothing to report of it");
    game.Begin(0);
    game.Choose(0x2000);
    const auto fields = decima::ReadRoomFields(game.tables);
    Check(fields && fields->state == 0 && fields->waiting == 1 && fields->offers == 5 && fields->first && fields->chosen,
          "the report says why a place does not count");
    Check(!decima::ReadRoomPlace(game.tables), "something was chosen and the body gets up");
    game.place.Put(0xB1, std::uint8_t{0});  // as 0x2042200 ends a place whose choice goes on
    Check(!decima::ReadRoomPlace(game.tables), "and it walks");
    game.Choose(0);
    Check(!decima::ReadRoomPlace(game.tables), "an ended place waits for nothing");
    game.Begin(9);
    Check(decima::ReadRoomPlace(game.tables) == decima::kPodPlace, "until it is at the next one");
    game.Begin(0, 0);
    Check(!decima::ReadRoomPlace(game.tables), "nothing to do is not a place to look around");
    game.Begin(0, 33);
    Check(!decima::ReadRoomPlace(game.tables), "nor is a count that the interface has no room for");
    game.Begin(0);
    game.world->Put(0x226470, Address{0});
    Check(!decima::ReadRoomPlace(game.tables), "the room is over");
    game.world->Put(0x226470, Address{8});
    Check(!decima::ReadRoomPlace(game.tables), "what cannot be read is no place");
    game.world_at = 0;
    Check(!decima::ReadRoomPlace(game.tables), "nor is a world that is not there yet");
}

void Marks() {
    Game game;
    const auto read = [&] { return decima::ReadRoomMarks(game.tables); };
    Check(read() && !read()->shown && !read()->looked_at && read()->action == -1, "no marks yet");
    game.Mark(0, 0, 307, 0x03);
    game.Mark(1, 1, 308, 0x07);
    game.Mark(2, 0, 309, 0x02);  // there, but the game keeps it from the player
    game.Mark(31, 8, 156, 0x05);
    const auto seen = read();
    Check(seen && seen->shown == 3 && seen->looked_at == 2, "those that the game shows, and those that the player looks at");
    Check(seen->action == 308, "with the action of the first of them");
    Check(seen->at[1].action == 308 && seen->at[1].place == std::array{1.25, -2., 3.} && seen->at[2].place[0] == 31.25, "and each has its place in the world");
    game.Mark(1, 9, 308, 0x07);
    Check(read()->shown == 2 && read()->action == 156, "an emptied one is gone, whatever its old flags say");
    game.marks.Put(0, Address{0x99});
    Check(!read(), "another type where the marks should be");
    game.parts_at = 0;
    Check(!read(), "no interface yet");
}

// What the game goes by when it takes the marks away (0xFFF900), and what keeps them as they are (0xF876F0).
void Held() {
    Game game;
    const auto read = [&] { return decima::ReadRoomHold(game.tables); };
    Check(!read().held() && !read().busy && !read().kept, "nobody speaks");
    for (const std::uint32_t bit : {0x1u, 0x4u, 0x10u, 0x100u, 0x400u, 0x1000u}) {
        game.speech.Put(0x50, bit);
        Check(read().held() && read().speech == bit, "somebody speaks, or waits to");
    }
    for (const std::uint32_t bit : {0x2u, 0x8u, 0x200u, 0x800u}) {
        game.speech.Put(0x50, bit);
        Check(!read().held(), "a speech that the game shows the marks with");
    }
    game.list.Put(0x30, game.first.at());
    game.first.Put(0x20, game.talk.at());
    Check(!read().talk, "a talk that does not run");
    game.talk.Put(0x10, std::uint8_t{1});
    Check(read().talk && read().held(), "a talk runs");
    game.list.Put(0x30, Address{0});
    game.marks.Put(0x730, std::uint8_t{1});
    Check(read().busy && !read().kept && !read().held(), "a mark that still moves");
    game.marks.Put(0x732, std::uint8_t{1});
    Check(read().kept, "and marks that are kept");
    game.speech_at = 0, game.talks_at = 0, game.parts_at = 0;
    Check(!read().held() && !read().busy && !read().speech, "what is not there holds nothing");
    auto old = game.tables;
    old.speech = old.talks = 0;
    Check(!decima::ReadRoomHold(old).held(), "nor does what nobody knows the place of");
}

void Prompts() {
    const std::array<int, 3> request{9, decima::kMenuAction, 218};
    Check(decima::PromptAction(request.data()) == decima::kMenuAction, "a request names its action");
    Check(!decima::PromptAction(nullptr) && !decima::PromptAction(reinterpret_cast<const void*>(0x10)), "and what is not there has none");
}

}  // namespace

int main() {
    Places();
    Marks();
    Held();
    Prompts();
    Check(!decima::ResolveRoomTables() && !decima::RoomPlace(), "another program has none of this");
    return 0;
}
