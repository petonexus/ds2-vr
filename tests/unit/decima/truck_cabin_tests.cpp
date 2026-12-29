#include "decima/truck_cabin.h"

#include <windows.h>

#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>

namespace {

void Check(bool ok, const char* why) {
    if (ok) return;
    std::fprintf(stderr, "truck cabin: %s\n", why);
    std::exit(1);
}

void Put(void* object, std::size_t offset, const auto& value) {
    std::memcpy(static_cast<std::byte*>(object) + offset, &value, sizeof(value));
}

}  // namespace

int main() {
    const auto module = reinterpret_cast<std::uintptr_t>(GetModuleHandleW(nullptr));
    const decima::PeoplesMovers movers{{}, {module + 0x33AF800, module + 0x33AB6B8}};
    alignas(8) std::array<std::byte, 0x600> truck{};
    alignas(8) std::array<std::byte, 0x240> model{};
    alignas(8) std::array<std::byte, 0x180> resource{};
    alignas(8) std::array<std::byte, 0x38> driver{}, handle{}, reference{};
    alignas(8) std::array<std::byte, 0x40> skeleton{};
    alignas(8) std::array<std::byte, 0x20> stick{};
    using Id = std::array<std::uint64_t, 2>;
    alignas(8) std::array<std::array<std::byte, 0x20>, 2> joints{};
    std::array<std::array<float, 12>, 2> matrices{};
    Put(truck.data(), 0, movers.vehicles[0]);
    Put(truck.data(), 0x68, handle.data());
    Put(truck.data(), 0xC8, model.data());
    Put(truck.data(), 0xE8, std::array<double, 3>{31, 42, 7});
    Put(truck.data(), 0x100, std::array<float, 9>{0, 1, 0, -1, 0, 0, 0, 0, 1});
    Put(truck.data(), 0x490, 1u);
    Put(truck.data(), 0x4E4, 2u);
    Put(truck.data(), 0x4FC, 1u);
    Put(truck.data(), 0x518, -.4f);
    Put(truck.data(), 0x584, .21f);
    Put(truck.data(), 0x5C0, driver.data());
    Put(driver.data(), 0, module + 0x325E2A0);
    Put(driver.data(), 8, -.2f);
    Put(driver.data(), 0xC, .4f);
    Put(driver.data(), 0x30, truck.data());
    Put(handle.data(), 0, reference.data());
    Put(handle.data(), 8, std::uint64_t{1} << 59);
    Put(reference.data(), 0x20, resource.data());
    Put(resource.data(), 0, module + 0x33AF710);
    Put(resource.data(), 0x170, stick.data());
    const Id id{123, 456};
    Put(stick.data(), 0x10, id);
    Put(joints[1].data(), 0, id);
    Put(model.data(), 0, module + 0x312F898);
    Put(model.data(), 0x48, truck.data());
    Put(model.data(), 0x230, 0u);
    Put(model.data(), 0xF0, skeleton.data());
    Put(model.data(), 0xF8, 3u);
    Put(model.data(), 0x110, matrices.data());
    Put(model.data(), 0x118, matrices.data() + matrices.size());
    Put(skeleton.data(), 0, module + 0x344B558);
    Put(skeleton.data(), 0x30, 2u);
    Put(skeleton.data(), 0x34, 2u);
    Put(skeleton.data(), 0x38, joints.data());
    matrices[1] = {0, 0, 1, 1, 0, 1, 0, 2, -1, 0, 0, 3};

    decima::DrivenSample local{truck.data(), 0, false, reinterpret_cast<std::uintptr_t>(driver.data())};
    using Cabin = decima::TruckCabin;
    const auto read = [&] { return decima::ReadTruckCabin(local, movers); };
    const auto found = read();
    Check(found.state == Cabin::Sampled && found.sample && found.sample->index == 1 &&
              found.sample->stick.position == std::array<double, 3>{29, 43, 10},
          "the exact Stick ID resolves to the model point in world axes");
    Check(found.sample->stick.right.z == -1 && found.sample->stick.up.y == 1 &&
              found.sample->angle == .21f && found.sample->steering == .4f &&
              found.sample->drive == -.2f && found.sample->longitudinal == -.4f,
          "the model directions and signed native driving fields are independent");
    Check(!decima::ReadTruckStick(local, movers) && !decima::TruckHandle(*found.sample), "another joint is not the measured lever");
    // The cap stays on its joint while the cab leans half a metre out of the truck's own frame, as at 19:14 on 2026-12-21.
    auto leaning = *found.sample;
    leaning.index = 28;
    leaning.stick = {{31.5, 42.8, 9.4}, {1, 0, 0}, {0, .8f, -.6f}, {0, .6f, .8f}};
    const auto cap = decima::TruckHandle(leaning);
    Check(cap && std::abs((*cap)[0] - 31.504) < 1.e-5 && std::abs((*cap)[1] - (42.8 + .016 + .0912)) < 1.e-5 &&
              std::abs((*cap)[2] - (9.4 - .012 + .1216)) < 1.e-5,
          "a leaning cab keeps its handle");
    Put(joints[0].data(), 0, id);
    Check(read().state == Cabin::Stick, "an ambiguous ID cannot identify a part");
    Put(joints[0].data(), 0, Id{});
    Put(stick.data(), 0x10, Id{222, 456});
    Check(read().state == Cabin::Stick, "an absent Stick has no substitute joint");
    Put(stick.data(), 0x10, id);
    Put(model.data(), 0x118, matrices.data() + 1);
    Check(read().state == Cabin::Pose, "a short pose cannot provide geometry");
    Put(model.data(), 0x48, driver.data());
    Check(read().state == Cabin::Model, "the pose belongs to the truck");
    Put(handle.data(), 8, std::uint64_t{0});
    Check(read().state == Cabin::Resource, "the native resource reference must be live");
    local.driver = reinterpret_cast<std::uintptr_t>(model.data());
    Check(read().state == Cabin::Driver, "another driver cannot supply a local cab");
    local.driver = reinterpret_cast<std::uintptr_t>(driver.data());
    Put(truck.data(), 0x4FC, 0u);
    Check(read().state == Cabin::Driver, "an unbound truck exposes no local cabin");
}
