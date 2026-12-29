// The handlebar of the motorcycle, in a stand-in for the game's memory.
#include "decima/bike_bars.h"

#include <windows.h>

#include <cstdio>
#include <cstdlib>
#include <cstring>

namespace {

void Check(bool ok, const char* why) {
    if (ok) return;
    std::fprintf(stderr, "bike bars: %s\n", why);
    std::exit(1);
}

void Put(void* object, std::size_t offset, const auto& value) {
    std::memcpy(static_cast<std::byte*>(object) + offset, &value, sizeof(value));
}

}  // namespace

int main() {
    const auto module = reinterpret_cast<std::uintptr_t>(GetModuleHandleW(nullptr));
    const decima::PeoplesMovers movers{{}, {module + 0x33AF800, module + 0x33AB6B8}};
    using Id = std::array<std::uint64_t, 2>;
    alignas(8) std::array<std::byte, 0x600> bike{};
    alignas(8) std::array<std::byte, 0x240> model{};
    alignas(8) std::array<std::byte, 0x180> resource{};
    alignas(8) std::array<std::byte, 0x38> driver{}, handle{}, reference{};
    alignas(8) std::array<std::byte, 0x40> skeleton{};
    alignas(8) std::array<std::byte, 0x20> stick{}, throttle{};
    alignas(8) std::array<std::array<std::byte, 0x20>, 3> joints{};
    std::array<std::array<float, 12>, 3> matrices{};
    Put(bike.data(), 0, movers.vehicles[1]);
    Put(bike.data(), 0x68, handle.data());
    Put(bike.data(), 0xC8, model.data());
    Put(bike.data(), 0xE8, std::array<double, 3>{31, 42, 7});
    Put(bike.data(), 0x100, std::array<float, 9>{0, 1, 0, -1, 0, 0, 0, 0, 1});
    Put(bike.data(), 0x490, 2u);
    Put(bike.data(), 0x4E4, 2u);
    Put(bike.data(), 0x4FC, 1u);
    Put(bike.data(), 0x518, 3.f);
    Put(bike.data(), 0x584, .26f);
    Put(bike.data(), 0x5C0, driver.data());
    Put(driver.data(), 0, module + 0x325E2A0);
    Put(driver.data(), 8, .7f);
    Put(driver.data(), 0xC, .5f);
    Put(driver.data(), 0x30, bike.data());
    Put(handle.data(), 0, reference.data());
    Put(handle.data(), 8, std::uint64_t{1} << 59);
    Put(reference.data(), 0x20, resource.data());
    Put(resource.data(), 0, module + 0x33AB948);
    Put(resource.data(), 0x150, throttle.data());
    Put(resource.data(), 0x158, stick.data());
    Put(stick.data(), 0x10, Id{123, 456});
    Put(throttle.data(), 0x10, Id{77, 88});
    Put(joints[1].data(), 0, Id{123, 456});
    Put(joints[2].data(), 0, Id{77, 88});
    Put(model.data(), 0, module + 0x312F898);
    Put(model.data(), 0x48, bike.data());
    Put(model.data(), 0x230, 0u);
    Put(model.data(), 0xF0, skeleton.data());
    Put(model.data(), 0xF8, 3u);
    Put(model.data(), 0x110, matrices.data());
    Put(model.data(), 0x118, matrices.data() + matrices.size());
    Put(skeleton.data(), 0, module + 0x344B558);
    Put(skeleton.data(), 0x30, 3u);
    Put(skeleton.data(), 0x34, 3u);
    Put(skeleton.data(), 0x38, joints.data());
    matrices[1] = {1, 0, 0, 0, 0, 1, 0, 2, 0, 0, 1, 1};
    matrices[2] = {1, 0, 0, .4f, 0, 1, 0, 1.8f, 0, 0, 1, 1.1f};

    using Bars = decima::BikeBars;
    decima::DrivenSample local{bike.data(), 0, true, reinterpret_cast<std::uintptr_t>(driver.data())};
    std::optional<std::array<std::uint32_t, 2>> exact;
    const auto read = [&] { return decima::ReadBikeBars(local, movers, exact); };
    const auto found = read();
    Check(found.state == Bars::Sampled && found.sample && found.sample->index == std::array<std::uint32_t, 2>{1, 2},
          "the bar and its right grip are found by their names");
    const auto near_to = [](const std::array<double, 3>& a, const std::array<double, 3>& b) {
        return std::abs(a[0] - b[0]) + std::abs(a[1] - b[1]) + std::abs(a[2] - b[2]) < 1.e-5;
    };
    Check(near_to(found.sample->bar.position, {29, 42, 8}) && near_to(found.sample->throttle.position, {29.2, 42.4, 8.1}),
          "both are in the world, by the bike's own axes");
    Check(found.sample->angle == .26f && found.sample->steering == .5f && found.sample->drive == .7f && found.sample->longitudinal == 3.f,
          "with the driving of the same moment");
    exact = found.sample->index;
    Check(read().state == Bars::Sampled, "known joints need no search");
    exact = {{0, 2}};
    Check(read().state == Bars::Joints, "a joint with another name is not the bar");
    exact.reset();
    local.bike = false;
    Check(read().state == Bars::Driver, "a truck has no handlebar");
    local.bike = true;
    Put(bike.data(), 0, movers.vehicles[0]);
    Check(read().state == Bars::Driver, "nor has a bike with the truck's own type");
    Put(bike.data(), 0, movers.vehicles[1]);
    Put(resource.data(), 0, module + 0x33AF710);
    Check(read().state == Bars::Resource, "the truck's resource names other parts at these places");
    Put(resource.data(), 0, module + 0x33AB948);
    Put(resource.data(), 0x150, std::uintptr_t{0});
    Check(read().state == Bars::Resource, "both parts are needed");
    Put(resource.data(), 0x150, throttle.data());
    Put(bike.data(), 0x584, 1.2f);
    Check(read().state == Bars::Pose, "an angle that no bar has says the reading is of something else");
    Put(bike.data(), 0x584, .26f);
    Put(model.data(), 0xF8, 2u);
    Check(read().state == Bars::Pose, "a pose that is not finished is left alone");
    Put(model.data(), 0xF8, 3u);
    Put(bike.data(), 0x4E4, 1u);
    Check(read().state == Bars::Driver, "a rider who is getting on does not drive yet");
}
