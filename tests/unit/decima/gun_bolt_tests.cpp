// The slide and the sounds of a gun in the hand, on a gun laid out as the game's.
#include "decima/gun_bolt.h"

#include <array>
#include <cstddef>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>

namespace {

using Address = std::uintptr_t;

void Check(bool ok, const char* message) {
    if (ok) return;
    std::fprintf(stderr, "gun bolt: %s\n", message);
    std::exit(1);
}

std::string g_calls;

struct Fixture {
    alignas(16) std::array<std::byte, 0x2400> weapon{};
    alignas(16) std::array<std::byte, 0x300> parameters{};
    alignas(16) std::array<std::byte, 0x80> model{};
    alignas(16) std::array<std::byte, 0x40 * 12> variables{};
    decima::BoltCalls calls{
        [](void*, const void* sound, const void* joint) {
            std::array<std::uint64_t, 2> named{};
            std::memcpy(&named, joint, sizeof named);
            Check(!named[0] && !named[1], "the sound comes from the weapon itself");
            g_calls += "sound" + std::to_string(reinterpret_cast<Address>(sound)) + " ";
        },
        [](void*, int variable, const float* value, float seconds) {
            Check(seconds > 0 && seconds < .001f, "one pulse");
            g_calls += "slide" + std::to_string(variable) + "=" + std::to_string(int(*value)) + " ";
        }};

    Fixture() {
        g_calls.clear();
        Put(weapon, 0x2180, At(parameters));
        Put(weapon, 0x1DA0, At(model) + 0x20);
        Put(weapon, 0x1E28 + 7 * 4, std::int32_t{3});
        Put(weapon, 0x1E28 + 8 * 4, std::int32_t{5});
        Put(parameters, 0x288, Address{1});
        Put(parameters, 0x298, Address{2});
        Put(model, 0x58, At(variables) + 0x40);  // what lies before the first variable looks like one
        Put(variables, 0xD, std::uint8_t{1});
        Put(variables, 4 * 0x40 + 0xD, std::uint8_t{1});
        Put(variables, 6 * 0x40 + 0xD, std::uint8_t{2});
    }
    Address At(const auto& object) const { return reinterpret_cast<Address>(object.data()); }
    void Put(auto& object, std::size_t offset, auto value) { std::memcpy(object.data() + offset, &value, sizeof value); }
};

}  // namespace

int main() {
    {
        Fixture f;
        decima::ClickEmpty(f.At(f.weapon), f.calls);
        decima::SlideBolt(f.At(f.weapon), f.calls);
        Check(g_calls == "sound2 sound1 slide3=17 ", "the seat clicks, and the slide moves with a sound");
        g_calls.clear();
        f.Put(f.weapon, 0x21CC, std::uint32_t{1});
        decima::SlideBolt(f.At(f.weapon), f.calls);
        Check(g_calls == "sound1 slide5=18 ", "the second mode of a gun has a slide of its own");
    }
    const auto still = [](const char* why, auto change) {
        Fixture f;
        f.Put(f.parameters, 0x288, Address{0});
        change(f);
        decima::SlideBolt(f.At(f.weapon), f.calls);
        Check(g_calls.empty(), why);
    };
    still("a gun without a model", [](Fixture& f) { f.Put(f.weapon, 0x1DA0, Address{0}); });
    still("a gun without a slide", [](Fixture& f) { f.Put(f.weapon, 0x1E28 + 7 * 4, std::int32_t{-1}); });
    still("a variable of another type", [](Fixture& f) { f.Put(f.variables, 4 * 0x40 + 0xD, std::uint8_t{0}); });
    still("a mode out of range", [](Fixture& f) { f.Put(f.weapon, 0x21CC, std::uint32_t{2}); });
    still("a model without variables", [](Fixture& f) { f.Put(f.model, 0x58, Address{0}); });

    // The function is found through the call in the reload state, and only when it starts as it does in this build.
    alignas(16) static std::array<std::uint8_t, 64> code{0xE8, 27, 0, 0, 0};
    std::memcpy(code.data() + 32, decima::kPulseStart.data(), decima::kPulseStart.size());
    const auto find = [](void*, const decima::Signature&) -> void* { return code.data(); };
    const auto calls = decima::ResolveBoltCalls(find, nullptr);
    Check(calls && reinterpret_cast<std::uint8_t*>(calls->pulse) == code.data() + 32, "the call names the function");
    code[40] = 0;
    Check(!decima::ResolveBoltCalls(find, nullptr), "another function is not called");
    Check(!decima::ResolveBoltCalls([](void*, const decima::Signature&) -> void* { return nullptr; }, nullptr), "nor one that is not there");
}
