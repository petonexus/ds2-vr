// The player's selector on a private inventory, with another weapon ahead of the one the player put away.
#include "gun_game.h"

namespace {

void OfferedSlotsKeepSameModelCopiesDistinct() {
    Fixture f;
    const auto player = At(f.player);
    Put(f.first, 0x2188, std::uint16_t{43});
    f.Row(2, 1, 43, 5);
    const Gun first{At(f.first), 2, 43}, second{At(f.second), 2, 43};
    f.Drawn(2, f.first);
    const auto saved = f.inventory;
    Check(OfferedGunSlot(player, f.tables, first) == 2u && !OfferedGunSlot(player, f.tables, second) &&
          f.inventory == saved, "the first offered copy has its own read-only slot");
    Pick(f.inventory, 2, false);
    f.Drawn(12, f.second);
    Check(OfferedGunSlot(player, f.tables, second) == 12u && !OfferedGunSlot(player, f.tables, first),
          "a second copy of the model cannot masquerade as the first slot");
    Put(f.selector, Fixture::Line(2) + 0xED, std::uint8_t{2});
    Check(!OfferedGunSlot(player, f.tables, second), "a slot that the native wheel will not equip cannot be offered");
}

void Pages() {
    Fixture f;
    std::array<Block, 96> weapons;
    Put(f.selector, 0x3A0 + 5, std::uint8_t{96});
    for (std::uint8_t i = 1; i < 96; ++i) {
        weapons[i].resize(0x2190);
        Put(weapons[i], 0x2180, At(f.params));
        Put(weapons[i], 0x2188, static_cast<std::uint16_t>(200 + i));
        Put(f.inventory, Slot(i) + 0x20, At(weapons[i]));
        f.Row(i, i, static_cast<std::uint16_t>(200 + i), 5);
    }
    Put(f.selector, Fixture::Line(1) + 0xED, std::uint8_t{2});  // the game's disabled row never occupies a sector
    auto initial = f.inventory;
    const auto catalog = ReadEquipmentCatalog(At(f.player), f.tables);
    Check(catalog && catalog->complete && catalog->count == 96 && catalog->rows[95].model == 295 &&
          catalog->rows[95].equip && !catalog->rows[1].equip,
          "catalog reaches the last native page and includes disabled entries without offering them");
    const auto preview = [&](unsigned page) {
        f.Sample(0);
        return f.input.Preview(At(f.player), f.tables, &f.hands, page);
    };
    const auto confirm = [&](unsigned slot) {
        return f.input.SelectOnPress(At(f.player), f.tables, &f.hands, false, slot);
    };
    for (unsigned page = 0; page < 12; ++page) {
        const auto items = preview(page);
        Check(items.count == (page == 11 ? 6u : 8u) && items.page == page && items.more == (page < 11),
              "paginate the eligible slots, including the partial last page");
        for (unsigned i = 0; i < items.count; ++i) {
            const unsigned slot = 2 + 8 * page + i;
            Check(items.rows[i].slot == slot && items.rows[i].weapon == 200 + slot, "each slot shows its native item ID");
        }
        Check(f.inventory == initial, "a page request cannot equip anything");
    }
    Check(!confirm(2) && f.inventory == initial, "a slot from another page cannot be chosen");
    Check(!preview(12).count && !preview(UINT_MAX).count && !confirm(95), "invalid pages leave no active offer");
    preview(11);
    Put(f.selector, Fixture::Line(95) + 0xED, std::uint8_t{2});
    Check(!confirm(95) && f.inventory == initial, "a withdrawn last-page offer is still checked at confirmation");
    Put(f.selector, Fixture::Line(95) + 0xED, std::uint8_t{0});
    preview(11);
    Pick(initial, 0, false);
    Pick(initial, 95, true);
    Index(initial, 95);
    Check(confirm(95) && f.inventory == initial, "last slot changes only by a confirmed, still-offered request");
}

void Wheel() {
    const auto show = [](Fixture& f) {
        Check(!f.Sample(0), "a released button prepares the selector");
        const auto before = f.inventory;
        const auto choices = f.input.Preview(At(f.player), f.tables, &f.hands);
        Check(f.inventory == before && choices.count == 2 && choices.rows[0].slot == 2 &&
              choices.rows[0].kind == core::Gear::Cord && choices.rows[1].slot == 12,
              "the preview lists eligible slots without moving anything");
        return choices;
    };
    const auto choose = [](Fixture& f, unsigned slot) {
        return f.input.SelectOnPress(At(f.player), f.tables, &f.hands, false, slot);
    };
    Fixture drawn;
    drawn.WithFirearm();
    Put(drawn.firearm, 0x3A, std::uint8_t{7});
    Check(show(drawn).rows[1].kind == core::Gear::Pistol, "the weapon parameters identify the pistol");
    auto expected = drawn.inventory;
    Pick(expected, 0, false);
    Pick(expected, 12, true);
    Index(expected, 12);
    Check(choose(drawn, 12) && drawn.inventory == expected, "a confirmed choice uses the normal equipment move");
    drawn.Drawn(12, drawn.second);
    Check(!choose(drawn, 2) && drawn.inventory == expected, "a preview is single use");
    Check(show(drawn).rows[1].equipped, "the wheel marks the current weapon");
    Check(!choose(drawn, 12) && drawn.inventory == expected, "choosing the equipped slot never stows it");
    show(drawn);
    Check(choose(drawn, 2), "a fresh preview can switch to another offered item");

    for (unsigned change = 0; change < 11; ++change) {
        Fixture f;
        show(f);
        switch (change) {
            case 0: Put(f.selector, Fixture::Line(2) + 0xED, std::uint8_t{2}); break;
            case 1: Put(f.selector, 0x3A0 + 6, std::uint8_t{1}); break;
            case 2: f.hands.cargo[0] = true; break;
            case 3: f.hands.action = 14; break;
            case 4: Put(f.buttons, 0x288, 0x800U); break;
            case 5: Put(f.second, 0x2188, std::uint16_t{72}); Put(f.selector, Fixture::Line(2) + 2, std::uint16_t{72}); break;
            case 6: Put(f.inventory, Slot(12) + 0x20, At(f.first)); break;
            case 7: Put(f.attack, 0x118, std::uint8_t{8}); break;
            case 8: f.commands[1] = std::byte{0}; break;
            case 9: f.Sample(0, false); f.Sample(0); break;
            case 10: f.WithFirearm(); break;
        }
        const auto before = f.inventory;
        Check(!choose(f, 12) && f.inventory == before, "a stale or conflicted selection is discarded without a fallback");
    }
    Fixture hidden;
    Put(hidden.selector, Fixture::Line(2) + 0xED, std::uint8_t{2});
    hidden.Sample(0);
    const auto before = hidden.inventory;
    Check(hidden.input.Preview(At(hidden.player), hidden.tables, &hidden.hands).count == 1, "a disabled row is absent");
    Put(hidden.selector, Fixture::Line(2) + 0xED, std::uint8_t{0});
    Check(!choose(hidden, 12) && hidden.inventory == before, "a slot absent from the preview cannot be chosen");
}

void ConstructionTools() {
    Fixture f;
    Put(f.params, 0x39, std::uint8_t{4});
    Put(f.params, 0x3A, std::uint8_t{31});
    Put(f.firearm, 0x39, std::uint8_t{2});
    Put(f.firearm, 0x3A, std::uint8_t{32});
    Put(f.second, 0x2180, At(f.firearm));
    Put(f.first, 0x2188, std::uint16_t{107});
    Put(f.second, 0x2188, std::uint16_t{109});
    f.Row(2, 1, 107, 4);
    f.Row(12, 2, 109, 2);
    const auto before = f.inventory;
    Check(!f.Sample(0), "release before opening the equipment wheel");
    const auto weapons = f.input.Preview(At(f.player), f.tables, &f.hands);
    Check(weapons.tab == core::GearTab::Weapons && weapons.count == 0, "an empty weapons tab can still show the tool switch");
    const auto tools = [&] { return f.input.Preview(At(f.player), f.tables, &f.hands, 0, core::GearTab::Tools); };
    const auto choose = [&](unsigned slot) {
        return f.input.SelectOnPress(At(f.player), f.tables, &f.hands, false, slot);
    };
    const auto rows = tools();
    Check(rows.tab == core::GearTab::Tools && rows.count == 2 && rows.rows[0].kind == core::Gear::Ladder &&
          rows.rows[1].kind == core::Gear::ClimbingAnchor && before == f.inventory, "the builder details select the two traversal tools");
    Put(f.params, 0x3A, std::uint8_t{30});
    Check(!choose(2) && before == f.inventory, "a builder detail change invalidates the displayed offer");
    Put(f.first, 0x2188, std::uint16_t{104});
    f.Row(2, 1, 104, 4);
    Check(tools().rows[0].kind == core::Gear::Cqp, "a new preview identifies the builder kit");
    f.commands[2] = std::byte{0};
    Check(!choose(2) && before == f.inventory, "a withdrawn builder offer cannot equip");
    f.commands[2] = std::byte{1};
    Check(!f.Sample(1) && before == f.inventory && !f.Sample(0), "weapon recall does not pick builders");
    tools();
    auto expected = before;
    Pick(expected, 0, false);
    Pick(expected, 12, true);
    Index(expected, 12);
    Check(choose(12) && f.inventory == expected && !choose(12), "only a fresh native offer can equip one selected tool");
}

// X carries the packed piece itself: only what the game offers to its right hand (command 3), and only into empty hands.
void PackedTool() {
    struct Tools : Fixture {
        Block own{std::byte{0}, std::byte{1}, std::byte{1}, std::byte{0}, std::byte{1}, std::byte{1}, std::byte{1}, std::byte{0}};
        Block piece = Block(0x40);
        Tools() {
            Put(params, 0x39, std::uint8_t{4});
            Put(params, 0x3A, std::uint8_t{31});
            Put(first, 0x2188, std::uint16_t{107});
            Row(2, 1, 107, 4);
            Put(selector, Line(1) + 0x108, 2);
            Put(selector, Line(1) + 0x110, At(own));
            Put(piece, 0x18, std::uint64_t{0x51});
            Put(inventory, Slot(2) + 0x28, At(piece));
            Sample(0);
        }
        core::GearRow Shown() { return input.Preview(At(player), tables, &hands, 0, core::GearTab::Tools).rows[0]; }
        std::optional<GunSelector::Packed> Take(unsigned slot = 2) { return input.TakePacked(At(player), tables, &hands, slot); }
    };
    Tools f;
    const auto before = f.inventory;
    Check(f.Shown().takes, "the wheel knows that this one can be carried");
    const auto packed = f.Take();
    Check(packed && packed->piece == At(f.piece) && packed->id == 0x51 && f.inventory == before,
          "the piece of that slot, and the inventory stays as it was");
    Check(!f.Take(), "a preview is used up by it");
    f.Shown();
    Check(!f.Take(12), "an item that the page did not show");
    f.own[4] = std::byte{2};
    Check(f.Shown().takes && f.Take(), "a worn one too");
    Tools drawn;
    Check(!drawn.input.Preview(At(drawn.player), drawn.tables, &drawn.hands, 0, core::GearTab::Tools).in_hand, "nothing is out");
    drawn.Drawn(12, drawn.second);
    Check(drawn.input.Preview(At(drawn.player), drawn.tables, &drawn.hands, 0, core::GearTab::Tools).in_hand, "and the wheel knows when a gun is");
    for (int change = 0; change < 7; ++change) {
        Tools g;
        const auto spoil = [&] {
            switch (change) {
                case 0: g.own[5] = std::byte{0}; break;   // not enabled
                case 1: g.own[7] = std::byte{1}; break;   // the game is at it already
                case 2: g.own[4] = std::byte{5}; break;   // another command
                case 3: Put(g.inventory, Slot(2) + 0x28, Address{0}); break;
                case 4: g.Drawn(12, g.second); break;
                case 5: g.hands.cargo[1] = true; break;
                case 6: Put(g.selector, 0x3A0 + 6, std::uint8_t{1}); break;  // the game's own wheel
            }
        };
        Check(g.Shown().takes, "it can be carried");
        spoil();
        Check(!g.Take(), "and no longer once the game, the hands or the piece say otherwise");
        if (change < 5) Check(!g.Shown().takes, "nor does the wheel say so");
    }
}

// The gun of a packed piece, and that gun drawn without the wheel, on whatever page the wheel would have it.
void SlappedGun() {
    Fixture f;
    Block piece = Block(0x40), other = Block(0x40);
    const auto player = At(f.player);
    Put(f.inventory, Slot(12) + 0x28, At(piece));
    Put(f.inventory, Slot(2) + 0x28, At(other));
    Check(!GunOfPiece(player, f.tables, At(piece)), "a thing that is no firearm");
    f.WithFirearm();
    const auto gun = GunOfPiece(player, f.tables, At(piece));
    Check(gun && gun->weapon == At(f.second) && gun->id == 43, "the firearm of that piece");
    Check(!GunOfPiece(player, f.tables, At(other)) && !GunOfPiece(player, f.tables, 0) && !GunOfPiece(player, f.tables, 0x1234), "and of no other");
    f.Sample(0);
    auto expected = f.inventory;
    Pick(expected, 0, false);
    Pick(expected, 12, true);
    Index(expected, 12);
    f.hands.cargo[1] = true;
    Check(!f.input.Draw(player, f.tables, &f.hands, *gun), "not with cargo in a hand");
    f.hands.cargo[1] = false;
    f.Sample(0);
    Put(f.selector, Fixture::Line(2) + 0xED, std::uint8_t{2});
    Check(!f.input.Draw(player, f.tables, &f.hands, *gun), "nor before the game offers it");
    Put(f.selector, Fixture::Line(2) + 0xED, std::uint8_t{0});
    f.Sample(0);
    Check(f.input.Draw(player, f.tables, &f.hands, *gun) && f.inventory == expected, "then the game's own selection takes it");

    Fixture many;
    std::array<Block, 13> weapons;
    Put(many.selector, 0x3A0 + 5, std::uint8_t{13});
    for (std::uint8_t i = 1; i < 13; ++i) {
        weapons[i].resize(0x2190);
        Put(weapons[i], 0x2180, At(many.params));
        Put(weapons[i], 0x2188, static_cast<std::uint16_t>(200 + i));
        Put(many.inventory, Slot(i) + 0x20, At(weapons[i]));
        many.Row(i, i, static_cast<std::uint16_t>(200 + i), 5);
    }
    many.Sample(0);
    Check(many.input.Draw(At(many.player), many.tables, &many.hands, {At(weapons[11]), 211}), "on the second page of the wheel too");
    many.Sample(0);
    Check(!many.input.Draw(At(many.player), many.tables, &many.hands, {At(weapons[11]), 212}), "never another model in its place");
}

void Context() {
    Fixture f;
    const auto before = f.inventory;
    Check(!f.Sample(1) && f.inventory == before, "a press held on entry is not an edge");
    Fixture g;
    const auto inactive = g.inventory;
    Check(!g.Sample(0) && !g.Sample(1, false) && !g.Sample(1) && g.inventory == inactive, "tracking loss consumes a press");
    Fixture h;
    h.hands.flags[0] = 0;
    h.Refuse("third person with its selector hidden");
    Fixture riding;
    riding.hands.action = 14;
    riding.Refuse("a vehicle");
    Fixture carrying;
    carrying.hands.cargo[1] = true;
    carrying.Refuse("cargo in the right hand");
    Fixture menu;
    Put(menu.selector, 0x3A6, std::uint8_t{2});
    menu.Refuse("the game's own selector has the press");
    Put(menu.selector, 0x3A6, std::uint8_t{0});
    Check(!menu.Sample(2), "the press does not outlive the selector");
    for (const int flag : {1, 4}) {
        Fixture native;
        Put(native.selector, 0x3A6, static_cast<std::uint8_t>(flag));
        native.Refuse("the native wheel or its quick action is active");
    }
}

void Inconsistent() {
    Fixture index;
    Put(index.inventory, 0x18C4, 96);
    index.Refuse("an invalid remembered index");
    Fixture transition;
    transition.Drawn(12, transition.second);
    Put(transition.inventory, 0x18C4, 2);
    transition.Refuse("the game is changing weapons");
    Fixture flags;
    Pick(flags.inventory, 12, true);
    flags.Refuse("a different slot is already marked");
    Fixture range;
    Index(range.inventory, 96);
    range.Refuse("a slot past the last one");
    Fixture gun;
    gun.Drawn(12, gun.first);
    gun.Refuse("the weapon in use is not the selected slot's");
    Fixture type;
    type.Drawn(1, type.equipment);
    type.Refuse("an item without weapon parameters cannot be put away as a gun");
    Fixture empty;
    Put(empty.params, 0x39, std::uint8_t{10});
    empty.Refuse("equipment outside weapon categories");
    Fixture other;
    Put(other.attack, 0, Address{0x555});
    other.Refuse("another attack plugin");
    for (const auto state : {1, 3, 5, 6, 7, 8, 9}) {
        Fixture busy;
        busy.Drawn(12, busy.second, static_cast<std::uint8_t>(state));
        busy.Refuse("drawing, firing, reloading or putting away");
    }
}

bool RefusesWithoutFault(Fixture& f) {
    __try {
        return !f.Sample(0) && !f.Sample(1);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

void ReadOnly() {
    Fixture f;
    auto* pages = static_cast<std::byte*>(VirtualAlloc(nullptr, 8192, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE));
    if (!pages) std::abort();
    std::memcpy(pages, f.inventory.data(), f.inventory.size());
    Put(f.attack, 0x68, reinterpret_cast<Address>(pages));
    DWORD old;
    if (!VirtualProtect(pages + 4096, 4096, PAGE_READONLY, &old)) std::abort();
    Check(RefusesWithoutFault(f) && !std::memcmp(pages, f.inventory.data(), f.inventory.size()),
          "unwritable indices leave both marks untouched, without a fault");
    VirtualFree(pages, 0, MEM_RELEASE);
}

void Recall() {
    Fixture native;
    Put(native.inventory, 0x18C4, 12);
    native.Move(0, 12, "an empty hand can have a valid remembered item");
    native.Drawn(12, native.second);
    native.Move(12, 0, "stow leaves the remembered choice intact");
    native.Away();
    native.input = {};
    native.Move(0, 12, "a new VR session can draw the same weapon again");

    Fixture fresh;
    fresh.WithFirearm();
    fresh.Move(0, 12, "prefer a carried firearm over the first cord when there is no choice");
    Fixture cord;
    cord.WithFirearm();
    Put(cord.inventory, 0x18C4, 2);
    cord.Move(0, 2, "respect a deliberate cord choice even with a gun available");
    Fixture stale;
    stale.WithFirearm();
    Put(stale.inventory, 0x18C4, 18);
    stale.Move(0, 12, "skip empty remembered slots");
}

void Cycle() {
    Fixture f;
    f.WithFirearm();
    f.Drawn(12, f.second);
    f.Move(12, 2, "advance from the last firearm to the cord without stowing", true);
    f.Drawn(2, f.first);
    f.Move(2, 12, "advance from the cord to the next firearm", true);
    f.Drawn(12, f.second);
    f.Move(12, 0, "a plain press still puts it away");
    f.Away();
    f.Move(0, 2, "while empty, advance from the last confirmed selection", true);

    Fixture only;
    only.WithFirearm();
    only.Drawn(12, only.second);
    Put(only.inventory, Slot(2) + 0x20, Address{0});
    const auto before = only.inventory;
    Check(!only.Sample(0) && !only.Sample(1, true, true) && before == only.inventory, "cycling a single weapon does nothing");
}

void Available() {
    for (int fault = 0; fault < 9; ++fault) {
        Fixture f;
        f.WithFirearm();
        Put(f.inventory, Slot(2) + 0x20, Address{0});
        switch (fault) {
        case 0: Put(f.selector, 0x3A0 + 5, std::uint8_t{0}); break;
        case 1: Put(f.selector, 0x3A0 + 7 + 12, std::uint8_t{3}); break;
        case 2: Put(f.selector, 0x3A0 + 0xE7 + 2, std::uint8_t{11}); break;
        case 3: Put(f.selector, Fixture::Line(2) + 2, std::uint16_t{7}); break;
        case 4: Put(f.selector, Fixture::Line(2) + 4, std::uint8_t{2}); break;
        case 5: Put(f.selector, Fixture::Line(2) + 0xED, std::uint8_t{2}); break;
        case 6: Put(f.selector, Fixture::Line(2) + 0x108, 0); break;
        case 7: Put(f.commands, 1, std::uint8_t{0}); break;
        case 8: Put(f.commands, 3, std::uint8_t{1}); break;
        }
        f.Refuse("a missing, stale, filtered or disabled row stays out of VR");
    }
    Fixture wrong;
    Put(wrong.params, 0x39, std::uint8_t{9});
    wrong.Row(2, 1, 123, 9);
    wrong.Row(12, 2, 43, 9);
    wrong.Refuse("no automatic selection of unrelated equipment");
}

void GrenadeWheel() {
    Fixture f;
    Put(f.firearm, 0x39, std::uint8_t{2});  // a throwable whose detail 18 is a hand grenade
    Put(f.firearm, 0x3A, std::uint8_t{18});
    Put(f.firearm, 0x1D9, std::uint8_t{1});
    Put(f.second, 0x2180, At(f.firearm));
    f.Row(12, 2, 43, 2);
    f.Sample(0);
    const auto initial = f.inventory;
    const auto preview = [&] { return f.input.Preview(At(f.player), f.tables, &f.hands); };
    const auto confirm = [&] { return f.input.SelectOnPress(At(f.player), f.tables, &f.hands, false, 12); };
    const auto rows = preview();
    Check(rows.count == 2 && rows.rows[1].slot == 12 && f.inventory == initial,
          "the native offered hand grenade is visible without equipping it");
    f.input.Dismiss();
    Check(!confirm() && f.inventory == initial, "cancel cannot equip a grenade or consume anything");
    preview();
    Put(f.firearm, 0x1D9, std::uint8_t{0});
    Check(!confirm() && f.inventory == initial, "a changed item kind invalidates the pending selection");
    Put(f.firearm, 0x1D9, std::uint8_t{1});
    preview();
    auto want = initial;
    Pick(want, 0, false);
    Pick(want, 12, true);
    Index(want, 12);
    Check(confirm() && f.inventory == want && !confirm(), "only the native offer and a fresh confirmation equip the exact copy");
}

void MechanicalDogWheel() {
    Fixture f;
    Put(f.firearm, 0x39, std::uint8_t{2});
    Put(f.firearm, 0x3A, std::uint8_t{19});
    Put(f.firearm, 0x1D9, std::uint8_t{1});
    Put(f.second, 0x2180, At(f.firearm));
    Put(f.second, 0x2188, std::uint16_t{208});
    f.Row(12, 2, 208, 2);
    f.Sample(0);
    const auto initial = f.inventory;
    const auto preview = [&] { return f.input.Preview(At(f.player), f.tables, &f.hands); };
    const auto choose = [&] { return f.input.SelectOnPress(At(f.player), f.tables, &f.hands, false, 12); };
    const auto rows = preview();
    Check(rows.count == 2 && rows.rows[1].slot == 12 && rows.rows[1].kind == core::Gear::MechanicalDog &&
          f.inventory == initial, "the game offered a mechanical dog with its own name and slot");
    const auto catalog = ReadEquipmentCatalog(At(f.player), f.tables);
    Check(catalog && catalog->slots[12].grip == WeaponGrip::MechanicalDog && catalog->slots[12].grenade == true &&
          !catalog->slots[12].grenade_stock, "the native grenade flag does not give the mechanical dog grenade behavior");
    Put(f.selector, Fixture::Line(2) + 0xED, std::uint8_t{2});
    Check(!choose() && f.inventory == initial, "a withdrawn mechanical dog offer cannot still equip");
    Put(f.selector, Fixture::Line(2) + 0xED, std::uint8_t{0});
    preview();
    Put(f.firearm, 0x3A, std::uint8_t{18});
    Check(!choose() && f.inventory == initial && preview().count == 1, "conflicting detail cannot swap a dog for a grenade");
    Put(f.firearm, 0x3A, std::uint8_t{19});
    preview();
    auto want = initial;
    Pick(want, 0, false);
    Pick(want, 12, true);
    Index(want, 12);
    Check(choose() && f.inventory == want, "the verified native offer equips the mechanical dog through the normal selector");
}

// #143: 138 and 139 are the two that come back. The detail has to agree with the number.
void BoomerangWheel() {
    for (const std::uint16_t model : std::array<std::uint16_t, 2>{138, 139}) {
        Fixture f;
        Put(f.firearm, 0x39, std::uint8_t{2});
        Put(f.firearm, 0x3A, std::uint8_t{22});
        Put(f.second, 0x2180, At(f.firearm));
        Put(f.second, 0x2188, model);
        f.Row(12, 2, model, 2);
        f.Sample(0);
        const auto initial = f.inventory;
        const auto rows = f.input.Preview(At(f.player), f.tables, &f.hands);
        Check(rows.count == 2 && rows.rows[1].slot == 12 && rows.rows[1].kind == core::Gear::Boomerang && rows.rows[1].weapon == model &&
              f.inventory == initial, "the boomerang has a line in the wheel under its own name");
        const auto catalog = ReadEquipmentCatalog(At(f.player), f.tables);
        Check(catalog && catalog->slots[12].grip == WeaponGrip::Boomerang && !catalog->slots[12].grenade_stock,
              "and is no grenade, with no stock of them");
        auto want = initial;
        Pick(want, 0, false);
        Pick(want, 12, true);
        Index(want, 12);
        Check(f.input.SelectOnPress(At(f.player), f.tables, &f.hands, false, 12) && f.inventory == want, "the choice takes it out as the game does");
    }
    Fixture f;
    Put(f.firearm, 0x39, std::uint8_t{2});
    Put(f.firearm, 0x3A, std::uint8_t{20});
    Put(f.second, 0x2180, At(f.firearm));
    Put(f.second, 0x2188, std::uint16_t{138});
    f.Row(12, 2, 138, 2);
    f.Sample(0);
    Check(f.input.Preview(At(f.player), f.tables, &f.hands).count == 1, "its number with another detail stays out of the wheel");
}

// The game's word for the thing is in its description, whether it is a piece of cargo or not.
void LooseItemNames() {
    Fixture f;
    f.firearm.resize(0x2E0);
    f.tables.text = 0x300;
    Put(f.firearm, 0x39, std::uint8_t{7});
    Put(f.firearm, 0x3A, std::uint8_t{37});
    Put(f.second, 0x2180, At(f.firearm));
    Put(f.second, 0x2188, std::uint16_t{121});
    f.Row(12, 2, 121, 7);
    f.Sample(0);
    Block words(0x30);
    const auto say = [&](std::string_view text) {
        std::ranges::fill(words, std::byte{});
        Put(words, 0, f.tables.text);
        Put(words, 0x20, reinterpret_cast<Address>(text.data()));
        Put(words, 0x28, static_cast<std::uint16_t>(text.size()));
        Put(f.firearm, 0x2D0, At(words));
    };
    const auto page = [&] { return f.input.Preview(At(f.player), f.tables, &f.hands, 0, core::GearTab::Tools); };
    const auto reads = [&](std::string_view wanted) { return page().count == 1 && std::string_view(page().rows[0].text.data()) == wanted; };
    say("Own Word");
    Check(reads("Own Word"), "the item reads as the game calls it");
    // 38 letters, then one of two bytes that would be cut in half
    say("abcdefghijklmnopqrstuvwxyzabcdefghijkl\xC3\xA7\xC3\xA3o");
    Check(reads("abcdefghijklmnopqrstuvwxyzabcdefghijkl"), "a long name ends on a whole letter");
    say("Level {0}");
    const auto left_out = [&] { return !page().count && page().nameless[0] == 121 && !page().nameless[1] && !page().kept_back[0]; };
    Check(left_out(), "a text that waits for a value is no name, and what has none stays out of the wheel and is told by its number");
    say("Own Word");
    Put(words, 0, f.tables.text + 8);
    Check(left_out(), "and neither is what is no text of the game");
    Block entry(0x30);
    Put(entry, 0x20, At(words));
    Put(f.firearm, 0x2D0, Address{0});
    Put(f.firearm, 0x28, At(entry));
    Check(left_out(), "nor is it one in the entry of its menus");
    Put(words, 0, f.tables.text);
    Check(reads("Own Word") && !page().nameless[0], "without a name of its own, the item reads as in the game's menus");
    Check(!page().kept_back[0], "nothing is said to be held back while the game offers it");
    Put(f.selector, Fixture::Line(2) + 0xED, std::uint8_t{2});
    Check(!page().count && page().kept_back[0] == 121 && !page().kept_back[1], "what he carries and the game does not offer is told by its number");
}

// What the mod has no hold of its own for, by category and detail: in the tools, and only when it is on. The strikes from the ship are
// in the game's own wheel, and never here.
void LooseItems() {
    struct Kind { std::uint16_t model; std::uint8_t category, detail; bool shown; };
    for (const auto kind : {Kind{121, 7, 37, true}, {209, 2, 19, true}, {220, 2, 20, true}, {221, 2, 21, true}, {216, 9, 39, false},
                            {124, 6, 36, false}, {125, 3, 23, false}, {118, 8, 38, false}, {121, 7, 36, false}, {138, 2, 22, false}}) {
        Fixture f;
        Put(f.firearm, 0x39, kind.category);
        Put(f.firearm, 0x3A, kind.detail);
        Put(f.second, 0x2180, At(f.firearm));
        Put(f.second, 0x2188, kind.model);
        f.Row(12, 2, kind.model, kind.category);
        f.Sample(0);
        const auto page = [&](core::GearTab tab) { return f.input.Preview(At(f.player), f.tables, &f.hands, 0, tab); };
        const auto weapons = page(core::GearTab::Weapons).count;
        Check(weapons == (kind.model == 138 ? 2u : 1u), "it is no weapon of the wheel");
        Block words(0x30), entry(0x30);
        static constexpr std::string_view word = "Word";
        f.tables.text = 0x300;
        Put(words, 0, f.tables.text);
        Put(words, 0x20, reinterpret_cast<Address>(word.data()));
        Put(words, 0x28, static_cast<std::uint16_t>(word.size()));
        Put(entry, 0x20, At(words));
        Put(f.firearm, 0x28, At(entry));
        const auto rows = page(core::GearTab::Tools);
        Check(rows.count == (kind.shown ? 1u : 0u), "in the tools only when it is one of those");
        if (!kind.shown) continue;
        const auto& row = rows.rows[0];
        Check(row.kind == core::Gear::Item && row.slot == 12 && row.weapon == kind.model && row.firearm_detail == kind.detail && row.text.data() == word,
              "with its class and the game's word");
        auto want = f.inventory;
        Pick(want, 0, false);
        Pick(want, 12, true);
        Index(want, 12);
        Check(f.input.SelectOnPress(At(f.player), f.tables, &f.hands, false, 12) && f.inventory == want, "the choice takes it out as the game does");
    }
    LooseItemNames();
    static const std::atomic<double> off = 0;
    core::Ideas::Hear([](const char* name, double) { return std::string_view(name) == "idea.items" ? &off : nullptr; });
    Fixture f;
    Put(f.firearm, 0x39, std::uint8_t{7});
    Put(f.firearm, 0x3A, std::uint8_t{37});
    Put(f.second, 0x2180, At(f.firearm));
    Put(f.second, 0x2188, std::uint16_t{121});
    f.Row(12, 2, 121, 7);
    f.Sample(0);
    Check(!f.input.Preview(At(f.player), f.tables, &f.hands, 0, core::GearTab::Tools).count, "turned off, the wheel is as it was");
    core::Ideas::Hear([](const char*, double) { return static_cast<const std::atomic<double>*>(nullptr); });
}

void Choice() {
    Fixture first;
    first.Move(0, 2, "the first weapon on a fresh press changes only two marks and both indices");
    first.Drawn(2, first.first);
    Check(!first.Sample(2), "the press stays consumed as the attack plugin catches up");
    first.Move(2, 0, "put the ready weapon away");

    Fixture previous;
    previous.Drawn(12, previous.second, 4);
    previous.Move(12, 0, "put away the aimed weapon");
    previous.Away();
    Put(previous.inventory, Slot(12) + 0x20, Address{0});
    Put(previous.inventory, Slot(95) + 0x20, At(previous.second));
    previous.Row(95, 2, 43, 5);
    previous.Move(0, 95, "the same weapon still comes out after a slot change");

    Fixture replaced;
    replaced.Drawn(12, replaced.second);
    replaced.Move(12, 0, "put away before equipment changes");
    replaced.Away();
    Put(replaced.second, 0x2188, std::uint16_t{7});
    replaced.Move(0, 2, "a reused address does not recall a different weapon");

    Fixture new_inventory;
    new_inventory.Drawn(12, new_inventory.second);
    new_inventory.Move(12, 0, "put away before changing inventories");
    new_inventory.Away();
    Check(!new_inventory.Sample(0), "no new press before the change");
    auto old = new_inventory.inventory;
    Index(old, 0);  // the other inventory has no stored preference
    new_inventory.inventory.swap(old);
    Put(new_inventory.attack, 0x68, At(new_inventory.inventory));
    const auto fresh = new_inventory.inventory;
    Check(!new_inventory.Sample(1) && new_inventory.inventory == fresh, "no press carries over to a replacement inventory");
    new_inventory.Move(0, 2, "a new inventory has no remembered choice");
}
}  // namespace

// The game's two calls, on the made-up inventory: what they were given and the weapon that comes out.
struct Maker {
    static inline std::vector<Address> emptied, filled;
    static inline Block made = Block(0x2190);
    static inline bool knows = true;
    static void Empty(void* slot) {
        emptied.push_back(reinterpret_cast<Address>(slot));
        *reinterpret_cast<Address*>(reinterpret_cast<Address>(slot) + 0x20) = 0;
    }
    static void Fill(void* slot, std::uint16_t model) {
        filled.push_back(reinterpret_cast<Address>(slot));
        Put(made, 0x2188, model);
        if (knows) *reinterpret_cast<Address*>(reinterpret_cast<Address>(slot) + 0x20) = At(made);
    }
};

struct Trading : Fixture {
    Trading() {
        WithFirearm();
        Put(firearm, 0x3A, std::uint8_t{1});
        inventory.resize(0x4AE0);
        Put(attack, 0x68, At(inventory));
        Put(player, 0x56D0, At(inventory));
        Put(Maker::made, 0x2180, At(firearm));
        Maker::emptied.clear();
        Maker::filled.clear();
        Maker::knows = true;
    }
    GunTrade Trade(std::uint16_t from, std::uint16_t to) {
        return TradeLongGun(At(player), tables, At(inventory), {Maker::Empty, Maker::Fill}, from, to, from ? At(Maker::made) : 0);
    }
    void Untouched(GunTrade::Result why, std::uint16_t from, std::uint16_t to, const char* what) {
        const auto before = inventory;
        Check(Trade(from, to).result == why && inventory == before && Maker::emptied.empty() && Maker::filled.empty(), what);
    }
};

void TradeGuns() {
    {
        Trading t;
        const auto there = At(t.inventory) + Slot(12);
        const auto trade = t.Trade(0, 24);
        Check(trade.result == GunTrade::Done && trade.was == 43 && trade.made == At(Maker::made), "the trade identifies the new weapon");
        Check(Maker::emptied == std::vector{there} && Maker::filled == std::vector{there}, "its own slot is emptied and filled once");
        Check(t.inventory[0x4AD5] == std::byte{1}, "the game hears that the slots changed");
        Block twin = Maker::made;
        Put(t.inventory, Slot(10) + 0x20, At(twin));
        const auto back = t.Trade(24, 43);
        Check(back.result == GunTrade::Done && back.was == 24 && Maker::filled == std::vector{there, there}, "only the created copy is traded back");
    }
    {
        Trading t;
        Block twin(0x2190);
        Put(twin, 0x2180, At(t.firearm));
        Put(twin, 0x2188, std::uint16_t{43});
        Put(t.inventory, Slot(14) + 0x20, At(twin));
        const auto there = At(t.inventory) + Slot(12);
        Check(t.Trade(0, 24).result == GunTrade::Done, "one of two alike makes room");
        const auto back = t.Trade(24, 43);
        Check(back.result == GunTrade::Done && back.was == 24 && Maker::filled == std::vector{there, there}, "and the other does not keep the given gun there");
    }
    {
        Trading t;
        Check(t.Trade(0, 39).result == GunTrade::Done, "a handgun is given in the place of a long gun");
        Put(t.firearm, 0x3A, std::uint8_t{7});
        const auto next = t.Trade(39, 44);
        Check(next.result == GunTrade::Done && next.was == 39, "and makes room for the next one as a long gun does");
    }
    { Trading t; t.Untouched(GunTrade::Carried, 0, 43, "a gun already carried is not made again"); }
    { Trading t; t.Untouched(GunTrade::NoGun, 37, 24, "a gun that is not carried makes no room"); }
    { Trading t; Put(t.firearm, 0x3A, std::uint8_t{7}); t.Untouched(GunTrade::NoGun, 0, 24, "a handgun makes no room"); }
    { Trading t; t.Drawn(12, t.second); t.Untouched(GunTrade::NotNow, 0, 24, "never with a weapon in the hand"); }
    { Trading t; Put(t.attack, 0x118, std::uint8_t{1}); t.Untouched(GunTrade::NotNow, 0, 24, "nor while one is drawn"); }
    { Trading t; Put(t.selector, 0x3A0 + 6, std::uint8_t{1}); t.Untouched(GunTrade::NotNow, 0, 24, "nor while the wheel is open"); }
    { Trading t; Put(t.player, 0x56D0, Address{0}); t.Untouched(GunTrade::NotNow, 0, 24, "nor in an inventory that is not the player's"); }
    { Trading t; Maker::knows = false; Check(t.Trade(0, 999).result == GunTrade::Failed, "a gun that the game does not know is told"); }
}

void CarriedOrNot() {
    Fixture f;
    const auto player = At(f.player);
    Check(Carries(player, f.tables, {At(f.second), 0, 43}) && Carries(player, f.tables, {At(f.first), 0, 123}), "a gun in the holster is carried");
    Check(!Carries(player, f.tables, {At(f.second), 0, 37}), "another model at that place is another gun");
    Put(f.inventory, Slot(12) + 0x20, Address{0});
    Check(!Carries(player, f.tables, {At(f.second), 0, 43}), "a gun that was left behind is not");
    Check(!Carries(player, f.tables, {}) && !Carries(0, f.tables, {At(f.first), 0, 123}), "nor is nothing, or nobody's");
}

int main() {
    {
        Fixture f;
        Put(f.inventory, Slot(1) + 0x20, Address{0});
        Put(f.params, 0x39, std::uint8_t{42});
        Put(f.params, 0x3A, std::uint8_t{89});
        f.Row(2, 1, 123, 42);
        f.Row(12, 2, 43, 42);
        const auto previous_inventory = f.inventory;
        const auto previous_wheel = f.selector;
        const auto catalog = ReadEquipmentCatalog(At(f.player), f.tables);
        Check(catalog && catalog->complete && catalog->count == 3 && catalog->slots[12].model == 43 &&
              catalog->slots[12].category == 42 && catalog->slots[12].detail == 89 && catalog->rows[2].mapped &&
              catalog->rows[2].equip, "an unrecognized native item keeps its raw model and category");
        Check(previous_inventory == f.inventory && previous_wheel == f.selector, "catalog observation changes no selection bytes");
        Put(f.selector, 0x3A0 + 5, std::uint8_t{4});
        f.Row(101, 3, 0, 0);
        const auto extra = ReadEquipmentCatalog(At(f.player), f.tables);
        Check(extra && extra->inventory_complete && !extra->complete && extra->selector_read &&
              extra->rows[0].state == CatalogRowState::Empty && extra->rows[2].state == CatalogRowState::Inventory &&
              extra->rows[3].state == CatalogRowState::NonInventory && extra->rows[3].reverse == 3 && !extra->rows[3].equip,
              "reciprocal selector-only rows are neither empty equipment nor failed reads");
        Put(f.selector, 0x3A0 + 7 + 101, std::uint8_t{2});
        const auto bad_external = ReadEquipmentCatalog(At(f.player), f.tables);
        Check(bad_external && bad_external->rows[3].state == CatalogRowState::Conflict && !bad_external->complete,
              "a stale non-inventory backlink is a conflict");
        Put(f.selector, 0x3A0 + 7 + 12, std::uint8_t{1});
        const auto partial = ReadEquipmentCatalog(At(f.player), f.tables);
        Check(partial && !partial->complete && partial->rows[2].model == 43 && !partial->rows[2].mapped,
              "a broken row link keeps its raw evidence without proving a complete catalog");
        Put(f.selector, 0x3A0 + 6, std::uint8_t{2});
        const auto busy = ReadEquipmentCatalog(At(f.player), f.tables);
        Check(busy && !busy->complete && !busy->selector_read && busy->slots[12].model == 43 && !busy->count,
              "carried items remain readable while the native selector is unavailable");
    }
    OfferedSlotsKeepSameModelCopiesDistinct();
    {
        Fixture f;
        auto* memory = VirtualAlloc(nullptr, 0x2000, MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE);
        if (!memory) std::abort();
        Put(f.selector, 0x3A0 + 5, std::uint8_t{13});
        f.Row(6, 12, 80, 2);
        std::memcpy(memory, f.selector.data(), 0x1000);
        DWORD previous = 0;
        if (!VirtualProtect(static_cast<std::byte*>(memory) + 0x1000, 0x1000, PAGE_NOACCESS, &previous)) std::abort();
        Put(f.global, 0x58, reinterpret_cast<Address>(memory));
        const auto catalog = ReadEquipmentCatalog(At(f.player), f.tables);
        Check(catalog && catalog->rows[12].slot == 6 && !catalog->rows[12].model &&
              catalog->rows[12].state == CatalogRowState::Unread && !catalog->complete,
              "an unreadable row payload never becomes an empty row");
        VirtualFree(memory, 0, MEM_RELEASE);
    }
    Context();
    Pages();
    Wheel();
    ConstructionTools();
    PackedTool();
    SlappedGun();
    Inconsistent();
    ReadOnly();
    Recall();
    Cycle();
    Available();
    Choice();
    GrenadeWheel();
    MechanicalDogWheel();
    BoomerangWheel();
    LooseItems();
    TradeGuns();
    CarriedOrNot();
    return failures != 0;
}
