// The size of the 3D interface's textures, in a stand-in for the game's memory.
#include "decima/interface_3d.h"

#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <limits>

namespace {

void Check(bool ok, const char* why) {
    if (ok) return;
    std::fprintf(stderr, "interface 3d: %s\n", why);
    std::exit(1);
}

using Bytes = std::array<std::byte, 0x100>;
void Put(Bytes& bytes, std::size_t at, const auto& value) { std::memcpy(bytes.data() + at, &value, sizeof value); }
void PutCode(Bytes& bytes, std::size_t at, std::initializer_list<std::uint8_t> code) {
    for (const auto byte : code) bytes[at++] = static_cast<std::byte>(byte);
}

alignas(8) Bytes g_function{}, g_manager{}, g_component{}, g_resource{}, g_block{};
std::uintptr_t g_slot = 0;  // the global of the game that points to the manager

// The code of the function from the load of the global on: mov rax, [rip + disp]; vmovss xmm2, [rax + 0x50].
void PutLoad() {
    const auto next = reinterpret_cast<std::intptr_t>(g_function.data()) + 0x1B + 7;
    const auto disp = static_cast<std::int32_t>(reinterpret_cast<std::intptr_t>(&g_slot) - next);
    PutCode(g_function, 0x1B, {0x48, 0x8B, 0x05});
    Put(g_function, 0x1E, disp);
    PutCode(g_function, 0x22, {0xC5, 0xFA, 0x10, 0x50, 0x50});
}

void Size(Bytes& resource, std::uint32_t width, std::uint32_t height) {
    Put(resource, 0x20, width);
    Put(resource, 0x24, height);
}

}  // namespace

int main() {
    PutLoad();
    Check(decima::DefaultScaleSlotAt(g_function.data()) == reinterpret_cast<std::uintptr_t>(&g_slot),
          "the global is found by the load in the function's own code");
    const auto saved = g_function;
    PutCode(g_function, 0x1B, {0x48, 0x8B, 0x0D});
    Check(decima::DefaultScaleSlotAt(g_function.data()) == 0, "a load into another register is not it");
    g_function = saved;
    PutCode(g_function, 0x22, {0xC5, 0xFA, 0x10, 0x50, 0x54});
    Check(decima::DefaultScaleSlotAt(g_function.data()) == 0, "nor is a load of another field");
    g_function = saved;
    Check(decima::DefaultScaleSlotAt(nullptr) == 0, "no function, no global");

    const auto slot = reinterpret_cast<std::uintptr_t>(&g_slot);
    Check(!decima::ReadDefaultScale(slot) && !decima::ReadDefaultScale(0), "no object yet, no default scale");
    g_slot = reinterpret_cast<std::uintptr_t>(g_manager.data());
    Put(g_manager, 0x50, 0.8333f);
    Check(decima::ReadDefaultScale(slot) == 0.8333f, "the default scale is the float at +0x50 of the object");

    Put(g_component, 0x30, g_resource.data());
    Size(g_resource, 1024, 512);
    Put(g_manager, 0x50, 0.5f);
    auto target = decima::ReadInterfaceTarget(g_component.data(), slot);
    Check(target && target->width == 1024 && target->height == 512 && target->scale == 0.5f && !target->own_scale &&
              target->created_width == 512 && target->created_height == 256,
          "with no block of its own the texture takes the default scale");

    Put(g_component, 0x58, g_block.data());
    Put(g_block, 0x1C, 0.25f);
    target = decima::ReadInterfaceTarget(g_component.data(), slot);
    Check(target && target->scale == 0.25f && target->own_scale && target->created_width == 256 && target->created_height == 128,
          "a block of its own gives the scale, whatever the default is");
    Check(decima::ReadInterfaceTarget(g_component.data(), 0).has_value(), "and then needs no default");

    Put(g_block, 0x1C, 0.8339f);
    Size(g_resource, 1000, 3);
    target = decima::ReadInterfaceTarget(g_component.data(), slot);
    Check(target && target->created_width == 833 && target->created_height == 2, "a size is cut, not rounded");

    for (const float scale : {0.0f, -2.0f, 0.0015f, std::numeric_limits<float>::quiet_NaN()}) {
        Put(g_block, 0x1C, scale);
        target = decima::ReadInterfaceTarget(g_component.data(), slot);
        Check(target && target->created_width == 1 && target->created_height == 1, "a size is never under 1");
    }
    Put(g_block, 0x1C, 1e9f);
    Size(g_resource, 4096, 4096);
    target = decima::ReadInterfaceTarget(g_component.data(), slot);
    Check(target && target->created_width == 1 && target->created_height == 1,
          "one that does not fit an int is the 1 that the game's conversion leaves");

    Put(g_block, 0x1C, 1.0f);
    Size(g_resource, 70000, 1);
    target = decima::ReadInterfaceTarget(g_component.data(), slot);
    Check(target && target->width == 70000 && target->created_width == 70000 - 65536, "the game keeps a size in 16 bits");

    Put(g_component, 0x58, std::uintptr_t{0x10});
    Check(!decima::ReadInterfaceTarget(g_component.data(), slot), "a block of its own that cannot be read is no scale");
    Put(g_component, 0x58, nullptr);
    g_slot = 0;
    Check(!decima::ReadInterfaceTarget(g_component.data(), slot), "no block and no object is no scale");
    g_slot = reinterpret_cast<std::uintptr_t>(g_manager.data());
    Put(g_component, 0x30, nullptr);
    Check(!decima::ReadInterfaceTarget(g_component.data(), slot), "no resource is no size");
    Put(g_component, 0x30, std::uintptr_t{0x10});
    Check(!decima::ReadInterfaceTarget(g_component.data(), slot), "nor is one that cannot be read");
    Check(!decima::ReadInterfaceTarget(nullptr, slot), "nor is no component");
    return 0;
}
