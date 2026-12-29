// The game's like as its step leaves it in the plugin and in the pad's prompt (issue 157), and the answer that only that prompt takes.
#include "decima/like_offer.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <memory>
#include <vector>

namespace {

using Address = std::uintptr_t;

void Check(bool ok, const char* why) {
    if (ok) return;
    std::fprintf(stderr, "like offer: %s\n", why);
    std::exit(1);
}

struct Block {
    std::vector<std::byte> bytes;
    explicit Block(std::size_t size) : bytes(size) {}
    Address at() const { return reinterpret_cast<Address>(bytes.data()); }
    template <class T>
    void Set(std::size_t offset, T value) { std::memcpy(bytes.data() + offset, &value, sizeof value); }
    int Byte(std::size_t offset) const { return static_cast<int>(bytes[offset]); }
};

constexpr std::size_t kPrompt = 0x25140 + 167 * 0xD8, kAnswered = kPrompt + 0xA8;

struct Game {
    Block player{0x5800}, controller{0x7600}, plugin{0x1000}, pad{0x38400}, actions{8};

    Game() {
        player.Set(0x5658, controller.at()), player.Set(0x56E0, pad.at());
        plugin.Set(0x28, controller.at()), plugin.Set(0x30, player.at()), plugin.Set(0x60, pad.at());
        controller.Set(0x73A0, actions.at());
        controller.Set(0x94 + 9 * 0x30 + 5 * 4, 1u << 7);  // page 9 lists function 167
        plugin.Set(0xC90, 0x1234u), plugin.Set(0xCE4, 77u);
        pad.Set(kPrompt + 4, 167u), pad.Set(kPrompt + 0x4C, 77u);
    }
    decima::LikeOffer Offer() const { return decima::ReadLikeOffer(plugin.at()); }
};

void Offers() {
    Game game;
    Check(decima::LikesFor(game.plugin.at(), game.player.at()), "the player's own plugin");
    Block other{0x5800};
    Check(!decima::LikesFor(game.plugin.at(), other.at()) && !decima::LikesFor(0, game.player.at()), "and nobody else's");
    const auto offer = game.Offer();
    Check(offer.open && offer.thing == 0x1234 && !offer.refused, "a like is on offer");

    const auto closed = [](const char* why, auto change) {
        Game game;
        change(game);
        Check(!game.Offer().open, why);
        const decima::LikeAnswer answer(game.plugin.at());
        Check(!game.pad.Byte(kAnswered), "and an answer stays out of the pad");
    };
    closed("another prompt", [](Game& g) { g.pad.Set(kPrompt + 0x4C, 78u); });
    closed("the plugin asks for none", [](Game& g) { g.plugin.Set(0xCE4, ~0u), g.pad.Set(kPrompt + 0x4C, ~0u); });
    closed("a prompt that the pad shows as refused", [](Game& g) { g.pad.Set(kPrompt + 0x16, std::uint8_t{1}); });
    closed("a page that does not list the like", [](Game& g) { g.controller.Set(0x94 + 9 * 0x30 + 5 * 4, 0u); });
    closed("a record of another function", [](Game& g) { g.pad.Set(kPrompt + 4, 166u); });

    game.plugin.Set(0xCAE, std::uint8_t{1});
    Check(game.Offer().refused && !game.Offer().open, "one that he gave already is there and closed");
    game.plugin.Set(0xC90, 0u);
    Check(!game.Offer().thing && !game.Offer().refused, "nothing before him");
}

void Answers() {
    Game game;
    {
        const decima::LikeAnswer answer(game.plugin.at());
        Check(game.pad.Byte(kAnswered) == 1, "the prompt is answered while it lives");
    }
    Check(!game.pad.Byte(kAnswered), "and no longer");
    { const decima::LikeAnswer none(0); }
    game.pad.Set(kAnswered, std::uint8_t{1});
    { const decima::LikeAnswer answer(game.plugin.at()); }
    Check(game.pad.Byte(kAnswered) == 1, "a press of the game's own is left as it is");

    game.plugin.Set(0xC94, 0x1234u), game.plugin.Set(0xDEC, 1.f);
    Check(decima::LikeGiven(game.plugin.at(), 0x1234), "given in this run");
    Check(!decima::LikeGiven(game.plugin.at(), 0x99) && !decima::LikeGiven(game.plugin.at(), 0), "to this thing and no other");
    game.plugin.Set(0xDEC, .98f);
    Check(!decima::LikeGiven(game.plugin.at(), 0x1234), "one of an earlier run is not");
}

void Things() {
    // The step loads the address of the list's holder from beside its own code.
    struct Code {
        std::array<std::uint8_t, 0x200> step{};
        Address holder = 0;
    };
    const auto code = std::make_unique<Code>();
    const auto load = reinterpret_cast<Address>(code.get()) + 0x135;
    const std::array<std::uint8_t, 3> mov{0x48, 0x8B, 0x05};
    std::memcpy(code->step.data() + 0x135, mov.data(), mov.size());
    const auto way = static_cast<std::int32_t>(reinterpret_cast<Address>(&code->holder) - (load + 7));
    std::memcpy(code->step.data() + 0x138, &way, sizeof way);

    Game game;
    game.player.Set(0xE8, std::array<double, 3>{1000, 2000, 50});
    Block holder{8}, list{0x28}, things{70 * 0x20};
    code->holder = holder.at();
    holder.Set(0, list.at());
    list.Set(0x18, 70), list.Set(0x20, things.at());
    for (int i = 0; i < 70; ++i) things.Set(i * 0x20, std::array<double, 3>{1100, 2000, 50});
    things.Set(67 * 0x20, std::array<double, 3>{1003, 2004, 50});
    const auto found = decima::ReadLikeThings(code.get(), game.player.at());
    Check(found && found->count == 70 && found->nearest && *found->nearest > 4.99f && *found->nearest < 5.01f, "the nearest of all of them");
    list.Set(0x18, 0);
    const auto none = decima::ReadLikeThings(code.get(), game.player.at());
    Check(none && !none->count && !none->nearest, "a world without one");
    code->step[0x135] = 0;
    Check(!decima::ReadLikeThings(code.get(), game.player.at()), "other code says nothing");
    Check(!decima::ReadLikeThings(nullptr, game.player.at()), "nor does none");
}

}  // namespace

int main() {
    Offers();
    Answers();
    Things();
    std::puts("like offer: ok");
}
