// The places of the player's room and what the game marks at them, in a stand-in for the game's memory.
#include "decima/private_room.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <memory>
#include <string_view>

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
    Check(fields->Place(std::uint8_t{0}) == 0 && !fields->Place(std::uint8_t{1}) && !fields->Place(),
          "only a stationary action approved at this exact place may keep its camera");
    Check(!decima::ReadRoomOffers(game.tables, 0, 1), "an action never carries choices forward");
    game.place.Put(0xB1, std::uint8_t{0});  // as 0x2042200 ends a place whose choice goes on
    Check(!decima::ReadRoomPlace(game.tables), "and it walks");
    Check(!decima::ReadRoomFields(game.tables)->Place(std::uint8_t{0}), "an action cannot keep an ended place alive");
    for (const auto state : {10, 12, 16, 255}) {
        game.Begin(static_cast<std::uint8_t>(state));
        game.Choose(0x2000);
        Check(!decima::ReadRoomFields(game.tables)->Place(static_cast<std::uint8_t>(state)), "no override for a scene or unknown place");
    }
    game.Begin(0);
    game.place.Put(0xB1, std::uint8_t{0});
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
    Check(seen->focus == 6, "focus belongs to the compact list of visible marks");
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

void RoomWords() {
    using Word = decima::RoomWord;
    Game game;
    Object<0x38> name;
    const Address type = 0x1000;
    name.Put(0, type);
    game.Mark(0, 0, 307, 0x01);
    game.Mark(1, 1, 307, 0x05);  // the same button can refer to a different choice
    game.Mark(2, 0, 308, 0x04);
    game.marks.Put(0x28 + 8, name.at());
    game.marks.Put(0x28 + 0x38 + 8, Address{0x10});
    game.marks.Put(0x28 + 2 * 0x38 + 8, name.at());
    const auto see = [&](std::string_view title) {
        name.Put(0x20, title.data());
        name.Put(0x28, static_cast<std::uint16_t>(title.size()));
        const auto read = decima::ReadRoomMarks(game.tables, type);
        Check(read && read->shown == 2 && read->focus == 2 && read->words[1] == Word::None && read->words[2] == Word::None,
              "only a visible mark with its own verified name can provide a caption");
        return read->words[0];
    };
    Check(see("Dormir") == Word::Sleep && see("SLEEP") == Word::Sleep, "bed in Portuguese and English");
    Check(see("Dormir até de Manhã") == Word::SleepMorning && see("Dormir até de Noite") == Word::SleepNight,
          "the two times offered at the same bed are distinct");
    for (const auto* title : {"Examinar Mesa", "Dormir até", "Dormir até de Manhã depois", "Não Dormir até de Noite",
                              "Dormir até de Tarde", "Dormir hasta la mañana", "Sleep until morning"})
        Check(see(title) == Word::None, "only the complete observed resource identifies a time of day");
    Check(see(" <b>Dormir</b> ") == Word::Sleep, "layout is not part of a name");
    Check(!decima::ReadRoomMarks(game.tables)->named, "the normal room follow does not sample text");
    Check(see("Personalizar a mochila") == Word::Pack && see("Customize Backpack") == Word::Pack, "equipment wall in both languages");
    Check(see("Personalizar Mochila") == Word::Pack, "the game's Portuguese backpack label omits the article");
    Check(see("Personalizar Visual") == Word::None && see("Personalizar Mochila depois") == Word::None,
          "neither the neighbouring outfit nor a longer label is the backpack");
    Check(see("Dormir depois") == Word::None && see("Backpack") == Word::None, "partial names and shared buttons are insufficient");
    for (const auto* title : {"", "Sleep mode", "Go to sleep", "Personalizar la mochila", "Schlafen", "眠る", "D\u043Ermir",
                              "Customise backpack", "Personalizar a mochila de %s", "Dormir?"})
        Check(see(title) == Word::None, "other spellings, scripts and longer actions stay native");
    Check(see(std::string_view("Dormir\0x", 8)) == Word::None && see("Sleep\xff") == Word::None, "malformed text is not a match");
    name.Put(0, type + 1);
    Check(see("Dormir") == Word::None, "unverified resource stays native");
    name.Put(0, type);
    for (int i = 0; i < 32; ++i) game.Mark(i, 0, 307, i == 31 ? 5 : 1);
    game.marks.Put(0x28 + 31 * 0x38 + 8, name.at());
    const auto full = decima::ReadRoomMarks(game.tables, type);
    Check(full && full->shown == 32 && full->focus == (1u << 31) && full->words.back() == Word::Sleep, "the last slot still fits");
}

void RoomOffers() {
    Game game;
    Object<0x38> name;
    const Address type = 0x1000;
    name.Put(0, type);
    name.Put(0x20, static_cast<const char*>("Dormir"));
    name.Put(0x28, std::uint16_t{6});
    game.Mark(0, 0, 307, 1);
    game.marks.Put(0x28 + 8, name.at());
    const auto offered = [&] {
        const auto marks = decima::ReadRoomOffers(game.tables, 0, type);
        return marks && marks->words[0] == decima::RoomWord::Sleep;
    };
    Check(!offered(), "leftover marks outside the room are not offers");
    game.Begin(0);
    Check(offered(), "the bed at a waiting place");
    const auto quiet = [&] {
        const auto marks = decima::ReadRoomOffers(game.tables, 0, type);
        return marks && marks->quiet;
    };
    Check(quiet(), "the caption can distinguish verified silence from a missing observation");
    game.speech.Put(0x50, std::uint32_t{2});
    Check(offered() && !quiet(), "a speech that leaves the marks up still counts as speech");
    game.speech.Put(0x50, std::uint32_t{0});
    game.list.Put(0x30, game.first.at());
    game.first.Put(0x20, game.talk.at());
    game.talk.Put(0x10, std::uint8_t{1});
    Check(!offered(), "a running conversation still withdraws captions");
    game.talk.Put(0x10, std::uint8_t{2});
    Check(!quiet(), "an unknown conversation state is not silence");
    game.talk.Put(0x10, std::uint8_t{0});
    Check(quiet(), "the conversation ended");
    game.first.Put(0x20, Address{8});
    Check(offered() && !quiet(), "an unreadable conversation cannot authorize the extra row");
    game.list.Put(0x30, Address{0});
    game.speech_at = 8;
    Check(offered() && !quiet(), "an unreadable speaker also vetoes the extra row");
    game.speech_at = game.speech.at();
    game.speech.Put(0x50, std::uint32_t{1});
    Check(!offered(), "no hint while somebody speaks");
    game.speech.Put(0x50, std::uint32_t{0});
    game.marks.Put(0x730, std::uint8_t{1});
    Check(!offered(), "a moving mark must settle");
    game.marks.Put(0x730, std::uint8_t{0});
    game.marks.Put(0x732, std::uint8_t{1});
    Check(!offered(), "no hint from kept marks");
    game.marks.Put(0x732, std::uint8_t{0});
    game.Mark(0, 0, 307, 4);
    Check(!offered(), "even a focused mark disappears as soon as the offer is withdrawn");
    game.Mark(0, 0, 307, 1);
    game.Choose(name.at());
    Check(!offered(), "a choice already made keeps no caption");
    game.Begin(1);
    Check(!offered(), "the same mark at another place is not this offer");
    game.Begin(0, 0);
    Check(!offered(), "the table offers nothing");
    game.Begin(0);
    game.parts_at = 0;
    Check(!offered(), "the interface was lost");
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
    RoomWords();
    RoomOffers();
    Held();
    Prompts();
    Check(!decima::ResolveRoomTables() && !decima::RoomPlace(), "another program has none of this");
    return 0;
}
