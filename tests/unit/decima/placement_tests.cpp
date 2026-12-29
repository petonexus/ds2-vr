#include "decima/placement.h"
#include "decima/placement_aim.h"
#include "decima/construction_witness.h"
#include "decima/gun_select.h"

#include <windows.h>

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <functional>
#include <vector>

namespace {

using Address = std::uintptr_t;
using Block = std::vector<std::byte>;
using decima::Placement;

void Check(bool condition, const char* why) {
    if (condition) return;
    std::fprintf(stderr, "construction observation: %s\n", why);
    std::exit(1);
}

Address At(const Block& bytes) { return reinterpret_cast<Address>(bytes.data()); }

void Put(Block& bytes, std::size_t offset, const auto& value) {
    if (offset + sizeof value > bytes.size()) std::abort();
    std::memcpy(bytes.data() + offset, &value, sizeof value);
}

struct Image {
    static constexpr Address selector = 0xA1DED00, key = 0x437CFD0, update = 0x200C5C0;
    const Address base = reinterpret_cast<Address>(VirtualAlloc(nullptr, selector + 4096, MEM_RESERVE, PAGE_NOACCESS));

    Image() {
        Check(base != 0, "reserve a sparse test image");
        for (const auto at : {selector, key, Address{0x438FA80}})
            Check(VirtualAlloc(reinterpret_cast<void*>(base + (at & ~Address{4095})), 4096, MEM_COMMIT, PAGE_READWRITE),
                  "commit the test data pages");
    }
    ~Image() { VirtualFree(reinterpret_cast<void*>(base), 0, MEM_RELEASE); }

    void Set(Address at, const auto& value) { std::memcpy(reinterpret_cast<void*>(base + at), &value, sizeof value); }
};

struct Fixture {
    Image image;
    Block player = Block(0x5700), controller = Block(0x7550), parent = Block(0x110), attack = Block(0x150);
    Block weapon = Block(0x2600), params = Block(0x200), behaviour = Block(0x710), table = Block(0x300);
    Block link = Block(16), preview = Block(0x130), config = Block(0x250), config2 = Block(0x250), source = Block(0xE0);
    Block components = Block(2 * sizeof(Address)), keys = Block(4), checks = Block(0x140), information = Block(0x70);
    Block hud = Block(0x60), selector = Block(0xFEA0);
    Block project_commands = Block(4);
    decima::GunTables tables{0x100, 0x200, image.base + Image::selector};

    Fixture() {
        Put(player, 0x5658, At(controller));
        Put(controller, 0, tables.controller);
        Put(controller, 0x73A0, At(parent));
        Put(controller, 0x288, std::uint32_t{1u << 16});  // action 176 held
        Put(controller, 0x2C4, std::uint32_t{1u << 27});  // action 283 pressed
        Put(controller, 0x28C, std::uint32_t{1u << 11});  // action 203 held
        Put(controller, 0x2BC, std::uint32_t{1u << 13});  // action 205 pressed
        Put(parent, 0x108, At(attack));
        Put(attack, 0, tables.attack);
        Put(attack, 0x118, std::uint8_t{4});
        Put(attack, 0x148, At(weapon) + 0x20);
        Put(weapon, 0x2180, At(params));
        Put(weapon, 0x2188, std::uint16_t{104});
        Put(weapon, 0x21C0, At(behaviour));
        Put(weapon, 0x338, At(source));
        Put(weapon, 0x2500, std::uint32_t{1});
        Put(weapon, 0x2508, Placement::Point{10, 20, 30});
        Put(source, 0xC8, Placement::Point{1, 2, 3});
        Put(params, 0x39, std::uint8_t{4});
        Put(params, 0x3A, std::uint8_t{30});
        Put(behaviour, 0, At(table));
        Put(table, 60 * sizeof(Address), image.base + 0x200CF20);
        Put(table, 86 * sizeof(Address), image.base + Image::update);
        Put(behaviour, 0x50, At(weapon));
        Put(behaviour, 0x5B0, At(link));
        Put(link, 8, At(config));
        Put(config, 0x248, std::uint8_t{5});
        Put(config2, 0x248, std::uint8_t{7});
        Put(config, 0x24C, std::uint8_t{1});
        Put(behaviour, 0x2E8, std::uint32_t{2});
        Put(behaviour, 0x2F0, std::uint32_t{0});
        Put(behaviour, 0x68, std::uint16_t{320});
        Put(behaviour, 0x70, At(config));
        Put(behaviour, 0x88, std::uint8_t{1});
        Put(behaviour, 0x90, std::uint16_t{321});
        Put(behaviour, 0x98, At(config2));
        Put(behaviour, 0xB0, std::uint8_t{1});
        Put(behaviour, 0x6F0, std::uint8_t{5});
        Put(behaviour, 0x6F8, At(preview));
        Put(preview, 0x98, std::uint64_t{2});
        Put(preview, 0xE8, Placement::Point{7, 8, 9});
        Put(preview, 0xA8, At(components));
        Put(preview, 0xB0, std::int32_t{2});
        Put(preview, 0xB8, At(keys));
        Put(keys, 0, std::uint16_t{12});
        Put(keys, 2, std::uint16_t{42});
        Put(components, 8, At(checks));
        Put(checks, 0x58, std::uint32_t{130});
        Put(checks, 0x60, At(information));
        image.Set(Image::key, std::array<std::uint16_t, 2>{42, 0});
        image.Set(Image::selector, At(hud));
        Put(hud, 0x58, At(selector));
        Put(selector, 0xFA68, std::array<std::uint8_t, 5>{1, 0, 1, 2, 1});
        Put(selector, 0xFA78, std::uint8_t{0x13});
        Put(selector, 0xFA7A, std::uint16_t{320});
        Put(selector, 0xFAC0, std::int32_t{1});
        Put(selector, 0xFAC8, At(project_commands));
        Put(project_commands, 0, std::array<std::uint8_t, 4>{0, 1, 1, 1});
        Put(selector, 0xFAD0, std::uint8_t{0x17});
        Put(selector, 0xFAD2, std::uint16_t{321});
    }

    std::optional<Placement> Read() const { return decima::ReadPlacement(At(player), tables); }
};

void HandAim() {
    const decima::BodyFrame neutral{{756, -538, 994}, {1, 0, 0}, {0, 1, 0}, {0, 0, 1}};
    const core::Pose aim{{0, 0.70710678f, 0, 0.70710678f}, {.25f, -.2f, -.5f}};
    const auto hand = decima::PlacementHand(neutral, aim);
    Check(hand && hand->position == Placement::Point{756.25, -537.5, 994 + static_cast<double>(-.2f)} &&
          core::Length(hand->forward - core::Vec3{-1, 0, 0}) < .0001f, "place the controller ray in neutral world axes");

    Block request(0xC0, std::byte{0x76});
    const Address owner = 0x1234;
    Put(request, 0x08, neutral.position);
    Put(request, 0x20, std::array{neutral.right, neutral.forward, neutral.up});
    Put(request, 0xA0, owner);
    const auto before = request;
    Check(!decima::RedirectPlacement(request.data(), owner + 1, *hand) && request == before,
          "foreign preview cannot redirect the native request");
    Check(decima::RedirectPlacement(request.data(), owner, *hand), "redirect the local preview request");
    const auto rewritten = decima::ReadWorldFrame(At(request) + 8);
    Check(rewritten && rewritten->position == hand->position &&
          core::Length(rewritten->forward - hand->forward) < .0001f &&
          std::memcmp(request.data(), before.data(), 8) == 0 &&
          std::memcmp(request.data() + 0x44, before.data() + 0x44, request.size() - 0x44) == 0,
          "only the native request's world transform changes");
}

void LadderIdentity() {
    Fixture f;
    Block ladder(0x80), plugin(0x600), carrier(0x58), carried(0x60), parameters(0x600);
    const decima::HandTables hands{0x300, 0x400, f.tables.controller};
    Put(f.player, 0x56C8, At(parameters));
    Put(f.player, 0x56D8, At(carrier));
    Put(carrier, 0, hands.carrier);
    Put(carrier, 0x50, At(carried));
    Put(parameters, 0, hands.parameters);
    Put(f.controller, 0x7548, std::uint32_t{24});
    Put(f.parent, 0xF8, At(plugin));
    Put(plugin, 0, f.image.base + 0x323EDA8);
    Put(plugin, 0x28, At(f.controller));
    Put(plugin, 0x30, At(f.player));
    Put(plugin, 0x5F0, std::uint64_t{444});
    Put(ladder, 0, f.image.base + 0x3291740);
    Put(ladder, 0x28, std::uint8_t{10});
    Put(ladder, 0x68, std::uint64_t{444});
    Put(ladder, 0x70, std::uint32_t{93});
    const auto target = decima::CreatedClimbTarget(ladder.data(), f.tables, 10);
    const auto same = [&] { return target && decima::ClimbingTarget(At(f.player), hands, f.tables, *target); };
    Check(same(), "the active ladder belongs to the witnessed construction");
    Put(ladder, 0x70, std::uint32_t{94});
    Check(!same(), "never credit a recycled ladder with a stale number");
    Put(ladder, 0x70, std::uint32_t{93});
    Put(ladder, 0x68, std::uint64_t{445});
    Check(!same(), "a matching plugin alone cannot authorize a stale handle");
    Put(ladder, 0x68, std::uint64_t{444});
    Put(ladder, 0x28, std::uint8_t{11});
    Check(!same(), "the ladder category must still be current");
}

void CreatedStructure() {
    Fixture f;
    Put(f.information, 0, f.image.base + 0x32868D0);
    Put(f.information, 0x10, std::uint8_t{10});
    Put(f.information, 0x6C, std::uint32_t{73});
    Check(decima::ConstructionNumber(f.information.data(), f.tables, 10) == 73u &&
          !decima::ConstructionNumber(f.information.data(), f.tables, 11), "match the native construction payload and its category");
    const Placement::Point origin{703.4, -501.2, 987.3};
    Put(f.information, 0x18, origin);
    Put(f.information, 0x30, std::array{core::Vec3{1, 0, 0}, core::Vec3{0, 1, 0}, core::Vec3{0, 0, 1}});
    const auto frame = decima::ReadConstructionPayload(f.information.data(), f.tables);
    Check(frame && frame->position == origin && frame->axis && (*frame->axis)[0] == 1,
          "the typed creation descriptor holds a placement frame apart from the visible mesh");
    Put(f.information, 0, f.image.base + 0x3292418);
    Check(!decima::ConstructionNumber(f.information.data(), f.tables, 10) &&
          !decima::ReadConstructionPayload(f.information.data(), f.tables)->position,
          "content frames are not creation descriptors");
    Put(f.information, 0, f.image.base + 0x32879B0);
    Check(!decima::ConstructionNumber(f.information.data(), f.tables, 10), "a post payload cannot stand in for a ladder");
    const auto raw = decima::ReadConstructionPayload(f.information.data(), f.tables);
    Check(raw && raw->table_rva == 0x32879B0 && raw->category_byte == 10 && raw->number_word == 73,
          "record the inconsistent payload without accepting its type for the trial");
    Put(f.information, 0x10, std::uint8_t{3});
    Check(decima::ConstructionNumber(f.information.data(), f.tables, 3) == 73u,
          "match the native post descriptor");
    Put(f.information, 0, f.image.base + 0x32808A0);
    Put(f.information, 0x10, std::uint8_t{10});
    Check(!decima::ConstructionNumber(f.information.data(), f.tables, 10), "a rope payload cannot stand in for a ladder");
    Put(f.information, 0x10, std::uint8_t{11});
    Check(decima::ConstructionNumber(f.information.data(), f.tables, 11) == 73u,
          "match the native field-rope descriptor at submission and materialization");
    Block structure(8), built_entity(0x130);
    Put(structure, 0, f.image.base + 0x3291740);
    const Placement::Point target{740, -540, 995};
    Put(built_entity, 0xE8, target);
    Put(built_entity, 0x100, std::array{core::Vec3{1, 0, 0}, core::Vec3{0, 1, 0}, core::Vec3{0, 0, 1}});
    Check(decima::BuiltPlacement(structure.data(), built_entity.data(), f.tables, 10) == target &&
          !decima::BuiltPlacement(structure.data(), built_entity.data(), f.tables, 11),
          "read the native built entity transform only for the matching structure type");
    Put(structure, 0, f.image.base + 0x327F920);
    Check(decima::BuiltPlacement(structure.data(), built_entity.data(), f.tables, 3) == target &&
          !decima::BuiltPlacement(structure.data(), built_entity.data(), f.tables, 4) &&
          !decima::CreatedClimbTarget(structure.data(), f.tables, 3), "a native PCC post receipt has the category 3 type");

    structure.resize(0x74);
    Put(f.information, 0x10, std::uint8_t{12});
    Check(!decima::ConstructionNumber(f.information.data(), f.tables, 12) &&
          !decima::BuiltPlacement(structure.data(), built_entity.data(), f.tables, 12),
          "neither a rope submission nor a post can stand in for a bridge");
    Put(f.information, 0, f.image.base + 0x327FC10);
    Put(structure, 0, f.image.base + 0x32838E8);
    Put(structure, 0x28, std::uint8_t{12});
    Put(structure, 0x70, std::uint32_t{73});
    Check(decima::WitnessedConstructionType(12) && decima::ConstructionNumber(f.information.data(), f.tables, 12) == 73u &&
          decima::BuiltConstructionNumber(structure.data(), f.tables, 12) == 73u &&
          decima::BuiltPlacement(structure.data(), built_entity.data(), f.tables, 12) == target &&
          !decima::CreatedClimbTarget(structure.data(), f.tables, 12), "typed PCC bridge payload and structure");
    Block parameters(0xCBC);
    const decima::HandTables hands{0, 0x1234, 0};
    Put(f.player, 0x56C8, At(parameters));
    Put(parameters, 0, hands.parameters);
    Put(parameters, 0xCB0, At(structure));
    Put(parameters, 0xCB8, std::uint32_t{73});
    Put(structure, 0, f.image.base + 0x32860A0);
    Put(structure, 0x28, std::uint8_t{11});
    Put(structure, 0x68, std::uint64_t{91});
    Put(structure, 0x70, std::uint32_t{73});
    Check(decima::BuiltConstructionNumber(structure.data(), f.tables, 11) == 73u &&
          !decima::BuiltConstructionNumber(structure.data(), f.tables, 10), "read a factory number only from the expected object type");
    f.image.Set(0x438FA80, std::array<std::uint16_t, 2>{42, 0});
    Put(f.keys, 0, std::uint16_t{42});
    Put(f.components, 0, At(f.checks));
    Put(f.checks, 0x58, At(structure));
    Put(built_entity, 0xA8, At(f.components));
    Put(built_entity, 0xB0, std::uint32_t{1});
    Put(built_entity, 0xB8, At(f.keys));
    Check(decima::RegisteredBuiltPlacement(structure.data(), built_entity.data(), f.tables, 11, 73u) == target &&
          !decima::RegisteredBuiltPlacement(structure.data(), built_entity.data(), f.tables, 11, 74u),
          "prove registration only for the queued construction number");
    Put(f.checks, 0x58, Address{0});
    Check(!decima::RegisteredBuiltPlacement(structure.data(), built_entity.data(), f.tables, 11, 73u),
          "a typed factory object without its entity backlink cannot prove placement");
    const auto attached = decima::AttachedFieldRope(At(f.player), hands, f.tables);
    Check(attached && attached->number == 73 && attached->structure == At(structure), "read the exact native attached rope");
    Put(parameters, 0xCB8, std::uint32_t{74});
    Check(!decima::AttachedFieldRope(At(f.player), hands, f.tables), "reject a stale attached rope reference");
}

void BuilderUnitCounts() {
    Fixture f;
    Put(f.weapon, 0, f.image.base + 0x33B1500);
    Put(f.table, 81 * sizeof(Address), f.image.base + 0x202AA60);
    Put(f.table, 82 * sizeof(Address), f.image.base + 0x202AB90);
    Put(f.behaviour, 0x624, std::array<std::uint32_t, 2>{2, 1});
    Put(f.config, 0, f.image.base + 0x33C4E80);
    Put(f.config, 0xD8, std::uint32_t{3});
    const auto counts = decima::ReadBuilderUnits(At(f.weapon), f.tables);
    Check(counts && counts->loaded == 2 && counts->reserve == 1 && counts->finite, "read units within the validated package");
    Put(f.config, 0, f.image.base + 0x33B1658);
    Check(!decima::ReadBuilderUnits(At(f.weapon), f.tables), "a magazine entity cannot stand in for ammunition parameters");
    Put(f.config, 0, f.image.base + 0x33C4E80);
    Put(f.config, 0x154, std::uint8_t{1});
    const auto infinite = decima::ReadBuilderUnits(At(f.weapon), f.tables);
    Check(infinite && !infinite->finite, "an infinite magazine is not a finite construction inventory");
    Put(f.table, 81 * sizeof(Address), Address{0});
    Check(!decima::ReadBuilderUnits(At(f.weapon), f.tables), "reject a behavior without the verified native consumption slot");
}

}  // namespace

int main() {
    HandAim();
    CreatedStructure();
    LadderIdentity();
    BuilderUnitCounts();
    Fixture f;
    const auto sample = f.Read();
    Check(sample && sample->tool == 104 && sample->project == 320 && sample->count == 2 &&
          sample->offers[1].id == 321 && sample->category == 5, "read confirmed equipment and its offered projects");
    Check(sample->visible && sample->position == Placement::Point{7, 8, 9} && sample->origin == Placement::Point{1, 2, 3} &&
          sample->aim_target == Placement::Point{10, 20, 30}, "keep preview, spawn transform and aim point distinct");
    Check(!decima::PreviewAxes(*sample), "an uninitialized frame cannot describe the ladder direction");
    Put(f.preview, 0x100, std::array<float, 9>{1, 0, 0, 0, 0, 1, 0, -1, 0});
    const auto axes = decima::PreviewAxes(*sample);
    Check(axes && (*axes)[1] == Placement::Point{0, 0, 1}, "read the observed axes of this exact visible preview");
    auto stale = *sample;
    stale.position = Placement::Point{7, 8, 10};
    Check(!decima::PreviewAxes(stale), "ignore an orientation from a different placement sample");
    stale = *sample;
    stale.visible = false;
    Check(!decima::PreviewAxes(stale), "no orientation for a hidden preview");
    Check(sample->restriction_mask == 130u && sample->menu && sample->menu->rows[sample->menu->cursor].id == 321 &&
          sample->input == Placement::Input{1, 8, 1, 4} && sample->information == At(f.information),
          "read preview identity and native actions separately from the highlighted project");
    Check(sample->menu->commands[0] && sample->menu->commands[0]->selectable && sample->menu->commands[0]->pending &&
          !sample->menu->commands[1], "a queued HUD command is separate from the highlighted row and active project");
    Check(sample->checks_weapon_readiness == true, "the native gate branches to weapon readiness with bit 1 removed");
    Check(sample->refused_by && std::ranges::none_of(*sample->refused_by, std::identity{}), "a site that is good has no mark");
    Put(f.checks, 0x78 + 5, std::uint8_t{1});
    Put(f.checks, 0x78 + 46, std::uint8_t{1});
    const auto marked = f.Read();
    Check(marked->refused_by && (*marked->refused_by)[5] && (*marked->refused_by)[46] && std::ranges::count(*marked->refused_by, true) == 2,
          "the checks that refused the site, each at its own place");
    Put(f.checks, 0x58, std::uint32_t{2});
    Check(f.Read()->checks_weapon_readiness == false, "mask 2 takes the direct native refusal branch");
    Put(f.table, 60 * sizeof(Address), Address{0});
    Check(!f.Read()->checks_weapon_readiness, "an unrecognized native gate leaves the branch unknown");
    Put(f.behaviour, 0x6F0, std::uint8_t{7});
    auto different = f.Read();
    Check(different && !different->position && !different->restriction_mask, "a stale preview is not reported as the active project's placement");
    Put(f.behaviour, 0x6F0, std::uint8_t{5});
    f.image.Set(Image::key, std::array<std::uint16_t, 2>{43, 0});
    auto missing = f.Read();
    Check(missing && missing->position && !missing->restriction_mask, "a missing restriction component does not authorize placement");
    Put(f.selector, 0xFA6B, std::uint8_t{13});
    Check(!f.Read()->menu, "ignore a malformed native offer list");
    Put(f.behaviour, 0x2F0, std::uint32_t{2});
    Check(!f.Read(), "reject an invalid current project index");
}
