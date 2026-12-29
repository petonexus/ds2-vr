#include "decima/menu_mouse.h"

#include "menu_game.h"

int main() {
    MenuGame game;
    const auto places = decima::ResolveMenuMouse(game.Code(0), game.Code(MenuGame::kHover));
    Check(places && places->pages == game.At(MenuGame::kPages) && places->input == game.At(MenuGame::kInput) &&
          places->mouse_used == game.At(MenuGame::kMouseUsed) && places->pad_used == game.At(MenuGame::kPadUsed), "the four places are in the code");
    Check(!decima::ResolveMenuMouse(game.Code(0), nullptr) && !decima::ResolveMenuMouse(game.Code(8), game.Code(MenuGame::kHover)),
          "other code gives none");

    auto mouse = decima::ReadMenuMouse(*places);
    Check(mouse && mouse->at == std::array{5, 6} && !mouse->present && !mouse->mouse_used && mouse->pad_used && !mouse->over && !mouse->first,
          "the new sample of the two, with a controller in use");
    Check(mouse->window == reinterpret_cast<void*>(std::uintptr_t{0x1234}), "the window that the place counts from");
    game.Set(0xC00 + 0x30, 2);
    mouse = decima::ReadMenuMouse(*places);
    Check(mouse && mouse->over == 2 && mouse->first == 0x77, "what lies under it");

    {
        const decima::MenuPointer pointer(*places, {300, 400});
        Check(pointer.points() && game.Pointer() == std::array{300, 400} && game.Get<std::uint8_t>(MenuGame::kDevice + 0x6C) == 1 &&
              game.Get<std::uint8_t>(MenuGame::kMouseUsed) == 1 && !game.Get<std::uint8_t>(MenuGame::kPadUsed), "the menus find a mouse there");
        Check(game.Get<int>(MenuGame::kDevice + 8) == 0, "the older sample stays");
    }
    Check(game.Untouched(), "and afterwards all is as it was");

    game.Set(MenuGame::kMouse, std::uintptr_t{0});
    Check(!decima::ReadMenuMouse(*places) && !decima::MenuPointer(*places, {1, 1}).points() && game.Untouched(), "without a mouse nothing is written");
    game.Set(MenuGame::kMouse, game.At(MenuGame::kDevice)), game.Set(MenuGame::kAsks, std::uint8_t{0x90});
    Check(!decima::ReadMenuMouse(*places), "nor is code read that is not the one expected");
}
