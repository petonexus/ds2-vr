// The second eye's plants get a place of their own for their shape, never that of the first eye, and only when it is written.
#include "decima/leaf_sway.h"

#include <array>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <memory>

namespace {

using namespace decima::leaf;

void Check(bool ok, const char* why) {
    if (ok) return;
    std::fprintf(stderr, "leaf_sway: %s\n", why);
    std::exit(1);
}

constexpr std::uint32_t kFrame = 0x5123;

struct Item {
    alignas(16) std::array<std::byte, 0x30> bytes{};
    std::array<std::byte, 3 * 0x90> plants{};
    template<class T> static void Put(auto& at, std::size_t offset, T value) { std::memcpy(at.data() + offset, &value, sizeof value); }

    explicit Item(const void* mesh, std::uint16_t count = 3, float place = 10) {
        Put(bytes, kItemMesh, reinterpret_cast<std::uintptr_t>(mesh) | 7);  // the low bits hold the technique
        Put(bytes, kItemPlants, reinterpret_cast<std::uintptr_t>(plants.data()) | 0x3ull << 54);
        Put(bytes, kItemCount, count);
        Put(bytes, kItemStride, std::uint16_t{0x90});
        for (int i = 0; i < 3; ++i) Put(plants, i * 0x90u + kPlantPlace + 12, place + static_cast<float>(i));
    }
};

struct Mesh {
    alignas(16) std::array<std::byte, 0x90> bytes{};
    std::array<std::byte, 0xD0> corners{};
    explicit Mesh(std::uint32_t flags = kMeshBends) {
        Item::Put(bytes, kMeshFlags, flags | 0x80000000u);
        Item::Put(bytes, kMeshCorners, corners.data());
        Item::Put(corners, kCornersCount, 0x1235u);
        Bent(kFrame);
    }
    // As the game writes it: the frame, the place now from bit 13 and the one before from bit 39, each with a mark that it is there.
    void Bent(std::uint32_t frame, std::uint64_t now = 0x2468, std::uint64_t before = 0x1356) {
        Item::Put(bytes, kMeshRing, frame & 0xFFFull | 1ull << 12 | now << 13 | 1ull << 38 | before << 39);
    }
    void Ring(std::uint64_t word) { Item::Put(bytes, kMeshRing, word); }
};

// The game's store of shapes: it notes what was asked of it.
struct Store {
    alignas(8) std::array<std::byte, 0x20> bytes{};
    std::uint32_t next = 0x8000, size = 0;
    int times = 0;
    explicit Store(std::uint32_t room = 1u << 24, std::uint32_t asked = 0) { Item::Put(bytes, kRingRoom, room), Item::Put(bytes, kRingAsked, asked); }
};
Store* g_store = nullptr;

std::int32_t Take(void* ring, std::uint32_t size, std::uint32_t align) {
    Check(ring == g_store->bytes.data() && align == 2, "the place is asked of the first eye's store, as the game asks");
    g_store->size = size;
    ++g_store->times;
    return static_cast<std::int32_t>(g_store->next += 0x100);
}

struct Eyes {
    std::unique_ptr<Shapes> shapes = std::make_unique<Shapes>();
    Store store;
    void Collected(const Item& item, std::uint32_t frame, const void* counts = nullptr) {
        g_store = &store;
        shapes->Collected(store.bytes.data(), item.bytes.data(), frame, counts, Take);
    }
    Shape Second(const Item& item, std::uint32_t frame, bool writes = true) { return shapes->Second(item.bytes.data(), frame, writes); }
};

}  // namespace

int main() {
    Mesh mesh;
    const Item first(mesh.bytes.data()), second(mesh.bytes.data());  // two lists in two places, with the same plants in them
    const auto draw = [&](Eyes& eyes, std::uint32_t frame) {
        mesh.Bent(frame);
        eyes.Collected(first, frame);
        return eyes.Second(second, frame);
    };
    {
        Eyes eyes;
        Check(eyes.Second(second, kFrame).kind == Shape::Still, "a plant that the first eye did not draw is left to the game");
        Check(draw(eyes, kFrame + 1).kind == Shape::Words, "a plant that the first eye drew gets a place");
    }
    {
        Eyes eyes;
        Check(draw(eyes, kFrame).kind == Shape::Still, "no place before a draw is known to write there");
        const auto start = draw(eyes, kFrame + 1), next = draw(eyes, kFrame + 2);
        Check(start.kind == Shape::Words && next.kind == Shape::Words, "then every frame");
        Check((start.now & kNowhere) != 0x1234 && (next.now & kNowhere) != 0x1234 && (next.before & kNowhere) != 0x9AB,
              "the second eye never writes into the first eye's place, nor measures from it");
        Check(start.now == (0x34000000u | 0x8200 / 2) && start.before == (0x12000000u | 0x8200 / 2), "no shape of its own before, no movement");
        Check(next.now == (0x34000000u | 0x8300 / 2) && next.before == (0x12000000u | 0x8200 / 2), "it moved since its own shape of the frame before");
        Check(eyes.store.size == 2 * 0x1235 * 3 && eyes.store.times == 3, "as much as the game asks for these plants, once a frame");
        eyes.Collected(first, kFrame + 2);
        Check(eyes.store.times == 3, "collected twice, one place");
        Check(eyes.Second(second, kFrame + 2, false).now == next.now, "every pass of a picture gets the same place");
        const auto late = eyes.Second(second, kFrame + 3);
        Check(late.kind == Shape::Words && (late.now & kNowhere) == (next.now & kNowhere) && (late.before & kNowhere) == (late.now & kNowhere),
              "a place one frame old is better than none, and nothing moved in it");
        Check(eyes.Second(second, kFrame + 4).kind == Shape::Still, "a place two frames old is gone");
        const auto back = draw(eyes, kFrame + 5);
        Check(back.kind == Shape::Words && (back.before & kNowhere) == (back.now & kNowhere), "a shape two frames old says nothing about the movement");
    }
    {
        // The two eyes are listed by threads of their own, so now and then the second one draws before the first one's plants are
        // collected (seen in S081, recordings 42, 43, 53 and 54: all its plants lost their vectors in the next frame).
        Eyes eyes;
        draw(eyes, kFrame);
        const auto on_time = draw(eyes, kFrame + 1), late = eyes.Second(second, kFrame + 2);
        mesh.Bent(kFrame + 2);
        eyes.Collected(first, kFrame + 2);
        Check((late.now & kNowhere) == (on_time.now & kNowhere), "drawn before it is collected, the shape goes to the place of the frame before");
        const auto later = eyes.Second(second, kFrame + 2, false);
        Check(later.now == late.now && later.before == late.before, "and the later passes of that picture read it there");
        const auto next = draw(eyes, kFrame + 3), after = draw(eyes, kFrame + 4);
        Check(next.kind == Shape::Words && (next.before & kNowhere) == (next.now & kNowhere),
              "a place that no draw wrote to is never taken for the shape of the frame before");
        Check((after.before & kNowhere) == (next.now & kNowhere) && after.now != next.now, "and the frame after knows again how far it moved");
        const auto again = eyes.Second(second, kFrame + 5);
        mesh.Bent(kFrame + 5);
        eyes.Collected(first, kFrame + 5);
        const auto twice = eyes.Second(second, kFrame + 6);
        Check((again.now & kNowhere) == (after.now & kNowhere) && twice.kind == Shape::Words && twice.now != again.now && (twice.before & kNowhere) == (twice.now & kNowhere),
              "late twice in a row, it writes to a place that is one frame old and reads the same one");
        Check(eyes.shapes->Take().late == 2, "and the count says how often it was late");
    }
    {
        Eyes eyes;
        for (std::uint32_t i = 0; i < 4; ++i) {
            mesh.Bent(kFrame + i);
            eyes.Collected(first, kFrame + i);
            Check(eyes.Second(second, kFrame + i, false).kind == Shape::Still, "what no draw writes is never read");
        }
    }
    {
        Eyes eyes;
        draw(eyes, kFrame);
        const Item fewer(mesh.bytes.data(), 2), elsewhere(mesh.bytes.data(), 3, 50);
        eyes.Second(fewer, kFrame), eyes.Second(elsewhere, kFrame);
        draw(eyes, kFrame + 1);
        Check(eyes.Second(fewer, kFrame + 1).kind == Shape::Still && eyes.Second(elsewhere, kFrame + 1).kind == Shape::Still, "other plants of the same kind get nothing");
    }
    {
        Eyes eyes;
        eyes.store = Store(1000000, 900000);
        draw(eyes, kFrame);
        Check(draw(eyes, kFrame + 1).kind == Shape::Still && !eyes.store.times, "a store that the first eye nearly fills is left to it");
        Check(eyes.shapes->Take().full == 2 && eyes.shapes->Take().full == 0, "and the count says so once");
    }
    {
        Eyes eyes;
        draw(eyes, kFrame);
        mesh.Bent(kFrame);
        eyes.Collected(first, kFrame + 1);
        Check(eyes.Second(second, kFrame + 1).kind == Shape::Words && eyes.store.times == 1, "a mesh not bent for this frame asks for nothing new");
        mesh.Ring(~0ull);
        eyes.Collected(first, 0x5FFF);  // its low bits are those of the mark that the game is still writing
        mesh.Ring(kFrame + 2 & 0xFFF);
        eyes.Collected(first, kFrame + 2);
        Check(eyes.store.times == 1, "nor one that is being written, nor one without room for the first eye");
    }
    {
        Mesh many(kMeshBends | kMeshMany), counted;
        Item::Put(many.bytes, kMeshTimes, std::uint16_t{4});
        Item::Put(counted.bytes, kMeshTimesAt, std::uint16_t{2});
        const std::array<std::uint32_t, 3> table{0, 0, 5};
        const void* counts = table.data();
        Eyes eyes;
        eyes.Collected(Item(many.bytes.data()), kFrame);
        Check(eyes.store.size == 2 * 0x1235 * 3 * 4, "a mesh drawn several times over needs as many shapes");
        eyes.Collected(Item(counted.bytes.data()), kFrame, &counts);
        Check(eyes.store.size == 2 * 0x1235 * 3 * 5, "also where the game keeps the count in a list");
    }
    {
        Mesh each(kMeshBends | kMeshEach), stiff(0);
        const Item one(each.bytes.data()), other(stiff.bytes.data());
        Eyes eyes;
        for (std::uint32_t i = 0; i < 3; ++i) {
            each.Bent(kFrame + i), stiff.Bent(kFrame + i);
            eyes.Collected(one, kFrame + i), eyes.Collected(other, kFrame + i);
            Check(eyes.Second(one, kFrame + i).kind == Shape::Still, "a place in a record that both eyes read is not written by the second");
            Check(!Shapes::Bends(other.bytes.data()) && eyes.Second(other, kFrame + i).kind == Shape::Still, "a mesh that never bends is left alone");
        }
        Check(!eyes.store.times, "and neither asks for a place");
    }
    {
        Eyes eyes;
        eyes.store = Store(~0u);
        for (std::uint32_t i = 0; i < 20000; ++i) {
            mesh.Bent(kFrame + i / 40);
            eyes.Collected(Item(mesh.bytes.data(), 3, static_cast<float>(i)), kFrame + i / 40);
        }
        draw(eyes, kFrame + 500);
        Check(draw(eyes, kFrame + 501).kind == Shape::Words, "a long walk past many plants does not fill the notes");
    }
    {
        std::array<std::byte, 0x18> binding{}, table{};
        std::array<std::byte, 4 * kVariantSize> variants{};
        const auto set = [&](std::uint32_t technique, std::uint32_t flags) {
            Item::Put(variants, 3 * kVariantSize + kVariantFlags, flags);
            Item::Put(table, kTableVariants, variants.data());
            Item::Put(binding, kBoundTable, table.data());
            Item::Put(binding, kBoundTechnique, technique);
            Item::Put(binding, kBoundFirst, std::uint8_t{1});
            Item::Put(binding, kBoundVariant, 2u);
            return Shapes::Writes(binding.data());
        };
        Check(set(2, kVariantBends) && set(3, kVariantBends), "the first pass of a picture writes the shape");
        Check(!set(2, 0) && !set(5, kVariantBends), "a later one, or one of another kind, does not");
    }
    return 0;
}
