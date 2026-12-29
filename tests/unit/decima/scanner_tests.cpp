// The Odradek's sensor manager in a stand-in for the game's memory.
#include "decima/scanner.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>

#include "decima/record.h"

namespace {
using namespace decima;

void Check(bool ok, const char* why) {
    if (ok) return;
    std::fprintf(stderr, "scanner: %s\n", why);
    std::exit(1);
}

void Put(auto& bytes, std::size_t at, const auto& value) { std::memcpy(bytes.data() + at, &value, sizeof value); }

std::uintptr_t At(const void* where) { return reinterpret_cast<std::uintptr_t>(where); }

}  // namespace

int main() {
    // The type's own record, and a table whose first method is `lea rax, [record]; ret`, as the game's are.
    static Record record{};
    record.kind = 4;
    record.size = 0x200;
    alignas(8) static std::array<std::uint8_t, 8> method{0x48, 0x8D, 0x05, 0, 0, 0, 0, 0xC3};
    const auto reach = static_cast<std::int32_t>(At(&record) - (At(method.data()) + 7));
    std::memcpy(method.data() + 3, &reach, sizeof reach);
    static std::uintptr_t table[2]{At(method.data()), 0};

    alignas(8) static std::array<std::byte, 0x200> manager{};  // the size of the game's
    static std::uintptr_t pointer = 0;
    const ScannerPlaces places{At(&pointer), At(table), At(&record)};
    pointer = At(manager.data());
    Put(manager, 0, At(table));
    Put(manager, 0xA4, std::int32_t{1});  // as the constructor leaves it

    auto state = ReadScanner(places);
    Check(state && state->scans == 1 && !state->running, "a manager that has run no scan");

    Put(manager, 0xA4, std::int32_t{7});
    Put(manager, 0x28, std::uint8_t{1});
    state = ReadScanner(places);
    Check(state && state->scans == 7 && state->running, "the counter and the running byte, each from its own place");

    Put(manager, 0x28, std::uint32_t{0x100});
    state = ReadScanner(places);
    Check(state && !state->running && state->scans == 7, "the running byte is the byte alone, and its neighbours are not it");
    Put(manager, 0x28, std::uint8_t{0});
    Put(manager, 0x2A, std::uint8_t{3});
    Put(manager, 0xA0, std::int32_t{-1});
    Put(manager, 0xA8, std::int32_t{-1});
    state = ReadScanner(places);
    Check(state && !state->running && state->scans == 7, "neither the mode byte nor the dwords around the counter");

    Put(manager, 0xA4, std::int32_t{-5});
    state = ReadScanner(places);
    Check(state && state->scans == -5, "the counter is a signed dword, as `inc dword` makes it");
    Put(manager, 0xA4, std::int32_t{7});

    Put(manager, 0, At(table) + 8);
    Check(!ReadScanner(places), "an object that begins with another table is not a sensor manager");
    Put(manager, 0, At(table));
    Check(ReadScanner(places).has_value(), "the stand-in reads again once its table is right");

    record.kind = 3;
    Check(!ReadScanner(places), "a record that is not a compound is not the manager's type");
    record.kind = 4;
    record.size = 0x1F0;
    Check(!ReadScanner(places), "nor one of another size");
    record.size = 0x200;
    method[0] = 0x49;
    Check(!ReadScanner(places), "nor a table whose first method does not return the record");
    method[0] = 0x48;
    Check(ReadScanner(places).has_value(), "the stand-in reads again once its type is right");

    pointer = 0;
    Check(!ReadScanner(places), "a manager not made yet has nothing to read");
    pointer = 8;
    Check(!ReadScanner(places), "nor one whose pointer leads nowhere");
    pointer = At(manager.data());
    Check(!ReadScanner({0, At(table), At(&record)}), "no pointer at all");

    Check(!ReadScanner(), "outside the game there is no manager of its type");
    std::puts("scanner: all passed");
}
