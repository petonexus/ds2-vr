// Telling a person from the rest by the mover of a component's entity, in a stand-in for the game's memory.
#include "decima/near_camera.h"

#include <windows.h>

#include <array>
#include <cstddef>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <limits>

namespace {

void Check(bool ok, const char* why) {
    if (ok) return;
    std::fprintf(stderr, "near camera: %s\n", why);
    std::exit(1);
}

using Bytes = std::array<std::byte, 0x600>;
void Put(auto& bytes, std::size_t at, const auto& value) { std::memcpy(bytes.data() + at, &value, sizeof value); }

constexpr LONG64 kBoard = 0x800, kNative = 0x10000, kNew = 0x20000;
constexpr std::uintptr_t kShadowOffset = 0x2138;
struct ModelCall {
    LONG64 seen = 0;
    LONG64 set = 0;
    LONG64 clear = 0;
    bool interrupt = false;
    static void Apply(void* model, void* context) {
        auto& call = *static_cast<ModelCall*>(context);
        auto* shadow = reinterpret_cast<volatile LONG64*>(static_cast<std::byte*>(model) + kShadowOffset);
        call.seen = InterlockedOr64(shadow, 0);
        InterlockedOr64(shadow, call.set);
        InterlockedAnd64(shadow, ~call.clear);
        if (call.interrupt) RaiseException(0xE0000123, 0, 0, nullptr);
    }
};

void InterruptedBoardResolve(void* component, const void* player, ModelCall& call) {
    __try {
        decima::ApplyShownBody(component, player, ModelCall::Apply, &call);
    } __except (GetExceptionCode() == 0xE0000123 ? EXCEPTION_EXECUTE_HANDLER : EXCEPTION_CONTINUE_SEARCH) {
        return;
    }
    Check(false, "fixture interrupts inside the resolver");
}

// The box of what hangs from the player, and the opacity that its answer carries.
void WhatHeWears(std::uintptr_t base) {
    alignas(16) Bytes player{}, pack{}, piece{}, other{};
    alignas(16) std::array<std::byte, 0x100> on_pack{}, on_piece{};
    Put(on_pack, 0x48, pack.data());
    Put(on_piece, 0x48, piece.data());
    for (auto* entity : {&pack, &piece}) {
        Put(*entity, 0xE8, std::array<double, 3>{1, 2, 3});
        Put(*entity, 0x100, std::array<float, 9>{1, 0, 0, 0, 1, 0, 0, 0, 1});
        Put(*entity, 0x170, std::array<float, 8>{-.2f, -.1f, -.4f, 0, .2f, .1f, .4f, 0});
    }
    Check(!decima::WornBy(on_pack.data(), player.data()), "a backpack on the ground is not on him");
    Put(pack, 0x80, player.data());
    Put(piece, 0x80, pack.data());
    const auto worn = decima::WornBy(on_pack.data(), player.data());
    Check(worn && worn->entity == pack.data() && worn->links == 1 && worn->low.x == -.2f && worn->high.z == .4f &&
              worn->frame.position[2] == 3, "the backpack hangs from him");
    const auto load = decima::WornBy(on_piece.data(), player.data());
    Check(load && load->links == 2, "and the load from the backpack");
    Check(!decima::WornBy(on_piece.data(), other.data()) && !decima::WornBy(on_piece.data(), nullptr) &&
              !decima::WornBy(nullptr, player.data()), "nobody else's");
    // In a vehicle the game hangs him and his backpack from it, one beside the other (run S084/001).
    alignas(16) Bytes truck{}, freight{};
    alignas(16) std::array<std::byte, 0x100> on_freight{};
    Put(on_freight, 0x48, freight.data());
    for (std::size_t at = 0xE8; at < 0x190; ++at) freight[at] = piece[at];
    for (auto* entity : {&player, &pack, &freight}) Put(*entity, 0x80, truck.data());
    const std::array<const void*, 1> back{piece.data()};
    Check(decima::WornBy(on_pack.data(), player.data(), back, true) && decima::WornBy(on_piece.data(), player.data(), back),
          "what is on his back is on him in a vehicle too");
    Check(decima::WornBy(on_pack.data(), player.data(), {}, true) && !decima::WornBy(on_pack.data(), other.data(), {}, true), "an empty backpack as well, and only his");
    Check(!decima::WornBy(on_freight.data(), player.data(), back) && !decima::WornBy(on_piece.data(), player.data()), "the vehicle's own load is not");
    Put(truck, 0x80, truck.data());
    Put(player, 0x80, static_cast<const void*>(nullptr));
    Put(pack, 0x80, static_cast<const void*>(nullptr));
    Check(!decima::WornBy(on_pack.data(), player.data(), {}, true), "nor a backpack that hangs from nothing, like him");
    Check(decima::WornBy(on_pack.data(), player.data(), back, true).has_value(), "unless something on his back hangs from it");
    Put(pack, 0x80, piece.data());
    Check(!decima::WornBy(on_piece.data(), player.data()), "and a ring of parents ends");
    Put(pack, 0x80, player.data());
    Put(pack, 0x170, std::array<float, 8>{});
    Check(!decima::WornBy(on_pack.data(), player.data()), "a box that is not measured yet says nothing");

    alignas(8) std::array<std::byte, 0x18> message{};
    Put(message, 0, base + 0x3382030);
    Put(message, 0x10, .8f);
    Check(!decima::DimMesh(message.data(), .9f) && decima::AskedOpacity(message.data()) == .8f, "it never gets clearer");
    Check(decima::DimMesh(message.data(), .25f) && decima::AskedOpacity(message.data()) == .25f, "it fades");
    Check(decima::FillMesh(message.data()) && decima::AskedOpacity(message.data()) == 1.f && !decima::FillMesh(message.data()),
          "and what a hand takes is whole at once");
    Check(!decima::DimMesh(message.data(), std::numeric_limits<float>::quiet_NaN()), "a number that is none changes nothing");
    Put(message, 0, base);
    Check(!decima::DimMesh(message.data(), 0) && !decima::FillMesh(message.data()), "nor is another message touched");
}

}  // namespace

int main() {
    const auto base = reinterpret_cast<std::uintptr_t>(GetModuleHandleW(nullptr));
    {
        Check(decima::IsApplyModelVisibility(reinterpret_cast<void*>(base + 0xEC44D0)) &&
              !decima::IsApplyModelVisibility(reinterpret_cast<void*>(base + 0xEC44D1)) &&
              !decima::IsApplyModelVisibility(nullptr), "only the known resolver address can be hooked");
        alignas(8) static std::array<std::byte, 0x5800> player{}, other{};
        alignas(8) static std::array<std::byte, 0x2e40> model{};
        auto* shadow = reinterpret_cast<volatile LONG64*>(model.data() + kShadowOffset);
        Put(player, 0x5720, model.data());
        Put(model, 0x48, player.data());
        Put(model, 0, base + 0x324B8D8);
        Put(model, 0x2148, kBoard);
        ModelCall call{};
        const auto resolve = [&](const void* rider) { return decima::ApplyShownBody(model.data(), rider, ModelCall::Apply, &call); };
        InterlockedExchange64(shadow, kBoard);
        const auto before = model;
        Check(resolve(player.data()), "say that the game wanted a shadow only");
        Check(call.seen == 0 && model == before, "only the first-person reason is missing during native resolution");
        InterlockedExchange64(shadow, kNative);
        Check(!resolve(player.data()) && call.seen == kNative && *shadow == kNative, "without that reason the resolver runs as it is");
        InterlockedExchange64(shadow, kBoard);
        resolve(nullptr);
        Check(call.seen == kBoard && model == before, "a non-rider sees the ordinary shadow reason");
        resolve(other.data());
        Check(call.seen == kBoard && model == before, "a different player cannot change this component");
        Put(other, 0x5720, model.data());
        resolve(other.data());
        Check(call.seen == kBoard && model == before, "the reverse owner link must also agree");
        Put(model, 0, base + 0x324B8E0);
        resolve(player.data());
        Check(call.seen == kBoard, "an unknown table cannot change visibility");
        Put(model, 0, base + 0x324B8D8);
        InterlockedExchange64(shadow, kBoard | kNative);
        call.set = kNew;
        call.clear = kNative;
        resolve(player.data());
        Check(call.seen == kNative && *shadow == (kBoard | kNew), "preserve other reasons and changes to them during the call");
        InterlockedExchange64(shadow, kBoard);
        call.interrupt = true;
        InterruptedBoardResolve(model.data(), player.data(), call);
        Check(call.seen == 0 && *shadow == (kBoard | kNew), "restore the native request during an interruption");
    }
    {
        Check(decima::IsCarrierMeshAlpha(reinterpret_cast<void*>(base + 0x123C650)) &&
              !decima::IsCarrierMeshAlpha(reinterpret_cast<void*>(base + 0x123C651)) && !decima::IsCarrierMeshAlpha(nullptr),
              "only the known handler of the carrier can be hooked");
        alignas(8) static std::array<std::byte, 0x5800> player{};
        alignas(8) static std::array<std::byte, 0x7600> controller{};
        Check(!decima::RidesCarrier(nullptr) && !decima::RidesCarrier(player.data()), "nobody and no controller ride nothing");
        Put(player, 0x5658, controller.data());
        for (const std::uint32_t action : {1u, 14u, 28u, 30u}) {
            Put(controller, 0x7548, action);
            Check(!decima::RidesCarrier(player.data()), "walking or driving is not the ride on a carrier");
        }
        Put(controller, 0x7548, std::uint32_t{29});
        Check(decima::RidesCarrier(player.data()), "the action of the ride");
        alignas(8) std::array<std::byte, 0x20> message{};
        Put(message, 0x10, 1.f);
        Check(!decima::AskedOpacity(message.data()) && !decima::AskedOpacity(nullptr), "another message asks for no opacity");
        Put(message, 0, base + 0x3382030);
        const auto asked = decima::AskedOpacity(message.data());
        Check(asked == 1.f && !decima::ShowRiddenCarrier(message.data(), asked), "a carrier in sight is left as it is");
        Put(message, 0x10, 0.f);
        const auto zeroed = message;
        Check(!decima::ShowRiddenCarrier(message.data(), {}) && !decima::ShowRiddenCarrier(message.data(), 0.f) && message == zeroed,
              "nothing to put back when it was out of sight before");
        Check(decima::ShowRiddenCarrier(message.data(), .75f) && decima::AskedOpacity(message.data()) == .75f,
              "what the message asked for comes back, not more");
        alignas(8) std::array<std::byte, 0x60> piece{};
        Put(piece, 0x48, player.data());
        Check(decima::EntityOf(piece.data()) == player.data() && !decima::EntityOf(nullptr), "the owner of a component");
        alignas(8) static Bytes cord{}, carrier{}, load{}, glove{}, component_of{};
        Check(!decima::CarrierOfCord(cord.data()) && !decima::CarrierOfCord(nullptr), "a cord on its own hangs from no carrier");
        Put(cord, 0x50, carrier.data() + 0x20);
        Check(decima::CarrierOfCord(cord.data()) == carrier.data(), "the cord names the carrier, not itself");
        const auto on = [&](const void* entity, const void* cart) {
            Put(component_of, 0x48, entity);
            return decima::OnCarrier(component_of.data(), cart, player.data());
        };
        Check(on(carrier.data(), carrier.data()) && !on(load.data(), carrier.data()) && !on(carrier.data(), nullptr),
              "the carrier stays, and a box that lies elsewhere does not count as on it");
        Put(load, 0x80, carrier.data());
        Put(player, 0x80, carrier.data());
        Put(glove, 0x80, player.data());
        Check(on(load.data(), carrier.data()) && !on(player.data(), carrier.data()) && !on(glove.data(), carrier.data()),
              "its load stays with it. The rider and what he wears keep their own rule");
        alignas(8) static Bytes pack{}, box{}, beside{};
        Put(pack, 0x80, player.data());
        Put(box, 0x80, pack.data());
        const auto his = [&](const void* entity) {
            Put(component_of, 0x48, entity);
            return decima::OnPlayer(component_of.data(), player.data());
        };
        Check(his(player.data()) && his(pack.data()) && his(box.data()), "his body, his backpack and the cargo on it are his");
        Check(!his(beside.data()) && !his(carrier.data()) && !decima::OnPlayer(component_of.data(), nullptr) && !decima::OnPlayer(nullptr, player.data()),
              "what lies beside him is not, nor what he rides, nor anything while he is not known");
    }
    Check(decima::PeoplesMoversAt(reinterpret_cast<void*>(base + 0x1CC4460 + 1)).tables[0] == 0,
          "another build has no known movers");
    const auto movers = decima::PeoplesMoversAt(reinterpret_cast<void*>(base + 0x1CC4460));

    alignas(8) static Bytes component{}, entity{}, mover{};
    Put(component, 0x48, entity.data());
    Check(!decima::PersonOf(component.data(), movers), "an entity without a mover is no person");
    const auto unknown = decima::PeoplesMoversAt(nullptr);
    {
        alignas(8) static std::array<std::byte, 0x5700> player{};
        alignas(8) static std::array<std::byte, 0x7600> controller{};
        Bytes state{}, plugin{}, truck{};
        const auto driver = plugin.data() + 0x2A8;
        Put(player, 0x5658, controller.data());
        Put(controller, 0x7548, 14);
        Put(state, 0xA0, controller.data());
        Put(state, 0x190, plugin.data());
        Put(plugin, 0x2A8, base + 0x325E2A0);
        Put(plugin, 0x2A8 + 0x30, truck.data());
        Put(truck, 0, base + 0x33AF800);
        Put(truck, 0x490, 1);
        Put(truck, 0x5C0, driver);
        Put(truck, 0x4E4, 2);
        Put(truck, 0x4FC, 1);
        const auto sample = [&] { return decima::DrivenVehicle(state.data(), player.data(), movers); };
        for (const auto opacity : {0.f, .4f, 1.f}) {
            Put(truck, 0x560, opacity);
            const auto before = truck;
            const auto found = sample();
            Check(found && found->entity == truck.data() && found->opacity == opacity && before == truck,
                  "read only the local driver's own truck independently of a camera fade");
        }
        Put(truck, 0x560, -1.f);
        Check(!sample(), "ignore invalid opacity");
        Put(truck, 0x560, 1.f);
        Put(truck, 0x5C0, player.data());
        Check(!sample(), "a former driver cannot claim a truck");
        Put(truck, 0x5C0, driver);
        Put(truck, 0, base + 0x33AB6B8);
        Check(!sample(), "the bike is a different vehicle");
        Put(truck, 0, base + 0x33AF800);
        // The original handler has just copied the truck's opacity into its transient response.
        Check(decima::IsVehicleMeshAlpha(reinterpret_cast<void*>(base + 0x1F709C0)) &&
              !decima::IsVehicleMeshAlpha(reinterpret_cast<void*>(base + 0x1F709C1)) &&
              !decima::IsVehicleMeshAlpha(nullptr), "only a handler matched at the known build address");
        Bytes message{};
        Put(message, 0, base + 0x3382030);
        Put(truck, 0x560, 0.f);
        const auto before = truck;
        const auto unchanged = message;
        auto visible = message;
        Put(visible, 0x10, 1.f);
        auto local = sample().value();
        auto other = local;
        other.entity = state.data();
        const auto apply = [&](unsigned set = 182) {
            return decima::ShowDrivenVehicle(truck.data(), message.data(), local, movers, set);
        };
        Check(apply() && message == visible && truck == before,
              "restore only the local truck's temporary mesh response, never the vehicle field");
        message = unchanged;
        Check(!apply(177) && !apply(181) && !apply(183) && !apply(0), "on foot, bike, board and unknown camera retain the game's alpha");
        Check(!decima::ShowDrivenVehicle(truck.data(), message.data(), other, movers, 182) &&
              !decima::ShowDrivenVehicle(truck.data(), message.data(), {}, movers, 182) &&
              !decima::ShowDrivenVehicle(truck.data(), message.data(), local, unknown, 182),
              "another or unverified truck cannot borrow this driver's view");
        Put(truck, 0x4FC, 0);
        Check(!apply(), "the truck has lost its driver");
        Put(truck, 0x4FC, 1);
        Put(truck, 0x4E4, 4);
        Check(!apply(), "a different driver state retains the normal response");
        Put(truck, 0x4E4, 2);
        Put(plugin, 0x2A8 + 0x30, state.data());
        Check(!apply(), "a driver bound elsewhere no longer owns this vehicle");
        Put(plugin, 0x2A8 + 0x30, truck.data());
        Put(truck, 0, base + 0x33AB6B8);
        Check(!apply(), "never show a bike as a cab");
        Put(truck, 0x490, 2);
        const auto bike = truck;
        Check(sample() && sample()->bike && sample()->entity == truck.data(), "the bound bike can be observed without a proximity event");
        Check(!apply(181), "a different ride at the old address cannot inherit a mesh response");
        local = sample().value();
        other = local;
        other.entity = state.data();
        auto expired = local;
        ++expired.driver;
        Check(!decima::ShowDrivenVehicle(truck.data(), message.data(), expired, movers, 181),
              "the bike still matches the driver seen on the local camera thread");
        Check(!apply(182) && !apply(183) && !apply(187) && !apply(0), "a bike needs its own subjective camera");
        Check(!decima::ShowDrivenVehicle(truck.data(), message.data(), other, movers, 181) &&
              !decima::ShowDrivenVehicle(truck.data(), message.data(), local, unknown, 181),
              "the local rider is required and must be identified");
        Check(message == unchanged && apply(181) && message == visible && truck == bike,
              "only a verified bike rider's transient zero reply changes");
        message = unchanged;
        Put(truck, 0x4FC, 0);
        Check(!apply(181), "a bike without a driver stays native");
        Put(truck, 0x4FC, 1);
        Put(truck, 0x4E4, 3);
        Check(!apply(181), "the bike is no longer in the driving state");
        Put(truck, 0x4E4, 2);
        Put(plugin, 0x2A8 + 0x30, state.data());
        Check(!apply(181) && !sample(), "a former rider is not a local driver");
        Put(plugin, 0x2A8 + 0x30, truck.data());
        Put(truck, 0x560, .25f);
        Check(!apply(181) && message == unchanged, "no override during the bike's own partial fade");
        Put(truck, 0x560, 0.f);
        Put(message, 0x10, .25f);
        Check(!apply(181), "another component can already have changed the zero reply");
        message = unchanged;
        Put(truck, 0x490, 1);
        Check(!apply(181), "the correct type and tag must agree");

        Put(truck, 0, base + 0x33AF800);
        local = sample().value();
        Check(message == unchanged, "all refusals preserve the entire message");
        Put(message, 0, base + 0x3382038);
        Check(!apply(), "unknown message");
        message = unchanged;
        for (float alpha : {.5f, 1.f, -1.f, std::numeric_limits<float>::quiet_NaN()}) {
            Put(truck, 0x560, alpha);
            Put(message, 0x10, alpha);
            const auto preserved = message;
            Check(!apply() && message == preserved, "let the game handle partial, opaque or invalid inputs");
        }
        Put(truck, 0x560, 1.f);
        Put(controller, 0x7548, 1);
        Check(!sample(), "no truck after returning to action 1");
        Put(controller, 0x7548, 14);
        Put(state, 0xA0, state.data());
        Check(!sample(), "the player must own the active controller");
    }
    {
        // The vehicle's own camera fade takes a parked truck or motorcycle away when the camera leans over it. Its own answer is
        // one value to ask for at +0x564, and only where the game has asked for none.
        Check(decima::IsVehicleCameraFade(reinterpret_cast<void*>(base + 0x1F61750)) &&
              !decima::IsVehicleCameraFade(reinterpret_cast<void*>(base + 0x1F61751)) && !decima::IsVehicleCameraFade(nullptr),
              "only a handler matched at the known build address");
        for (const std::uintptr_t table : {0x33AF800, 0x33AB6B8}) {
            Bytes ride{};
            Put(ride, 0, base + table);
            Put(ride, 0x560, 1.f);
            Put(ride, 0x564, -1.f);
            auto asked = ride;
            Put(asked, 0x564, 1.f);
            Check(decima::KeepVehicleVisible(ride.data(), movers) && ride == asked,
                  "a truck or motorcycle without a request of the game's own asks for full opacity and nothing else");
            Check(decima::IsMotorcycle(ride.data(), movers) == (table == 0x33AB6B8) && !decima::IsMotorcycle(ride.data(), unknown) &&
                  !decima::IsMotorcycle(nullptr, movers), "a truck is not a motorcycle, and an unverified build knows neither");
            const auto before = ride;
            Check(!decima::KeepVehicleVisible(ride.data(), movers) && ride == before, "once is enough: the request stands");
            for (const float requested : {0.f, .3f, std::numeric_limits<float>::quiet_NaN()}) {
                Put(ride, 0x564, requested);
                const auto kept = ride;
                Check(!decima::KeepVehicleVisible(ride.data(), movers) && ride == kept, "a fade the game asked for is its own");
            }
            Put(ride, 0x564, -1.f);
            const auto waiting = ride;
            Check(!decima::KeepVehicleVisible(ride.data(), unknown) && !decima::KeepVehicleVisible(nullptr, movers) && ride == waiting,
                  "an unverified build or no vehicle changes nothing");
            Put(ride, 0, base + table + 8);
            const auto other = ride;
            Check(!decima::KeepVehicleVisible(ride.data(), movers) && ride == other, "another table is not a vehicle");
        }
    }
    for (const std::uintptr_t table : {0x33AF800, 0x33AB6B8}) {
        Put(entity, 0, base + table);
        Check(decima::VehicleAtCamera(component.data(), movers), "a known truck or bike bypasses the camera test");
        using Fade = decima::VehicleFade;
        const auto expect = [&](float alpha, Fade::Opacity expected) {
            Put(entity, 0x560, alpha);
            const Bytes before = entity;
            Fade result;
            Check(decima::VehicleAtCamera(component.data(), movers, &result) && result.bike == (table == 0x33AB6B8) &&
                  result.opacity == expected && entity == before, "observe the vehicle's own alpha without changing it");
        };
        expect(0, Fade::Invisible);
        expect(.4f, Fade::Partial);
        expect(1, Fade::Opaque);
        expect(-1, Fade::Unknown);
        expect(1.01f, Fade::Unknown);
        expect(std::numeric_limits<float>::quiet_NaN(), Fade::Unknown);
        Fade rejected{true, Fade::Opaque};
        Check(!decima::VehicleAtCamera(component.data(), unknown, &rejected) && rejected.opacity == Fade::Unknown,
              "unverified vehicle alpha is unavailable");
        Check(!decima::VehicleAtCamera(component.data(), unknown), "an unverified build cannot change a vehicle");
        Check(!decima::PersonOf(component.data(), movers), "a nearby vehicle does not count as a person");
        Put(entity, 0, base + table + 8);
        Check(!decima::VehicleAtCamera(component.data(), movers), "a nearby table is not the verified vehicle type");
    }
    Put(entity, 0, std::uintptr_t{});
    Check(!decima::VehicleAtCamera(component.data(), unknown) && !decima::VehicleAtCamera(nullptr, movers),
          "an empty table or missing component keeps the original fade");
    Put(entity, 0xC0, mover.data());
    Put(mover, 0, base + 0x33AF800);
    Check(!decima::VehicleAtCamera(component.data(), movers), "the vehicle table belongs to the entity, never the mover");
    for (const std::uintptr_t table : {0x337D010, 0x3387A00, 0x337DFF0, 0x337CDC8, 0x337C3B8, 0x33881C8, 0x3387ED0}) {
        Put(mover, 0, base + table);
        Check(decima::PersonOf(component.data(), movers) == entity.data(), "each of the seven movers of people makes a person");
    }
    Put(mover, 0, base + 0x324AFF8);  // the player's
    Check(!decima::PersonOf(component.data(), movers), "the player walks with another mover");
    Put(mover, 0, std::uintptr_t{0});
    Check(!decima::PersonOf(component.data(), decima::PeoplesMovers{}), "a mover without a table is nothing known");
    Put(mover, 0, base + 0x337D010);
    Check(!decima::PersonOf(component.data(), decima::PeoplesMovers{}), "nor is a person of another build");
    Put(component, 0x48, nullptr);
    Check(!decima::PersonOf(component.data(), movers) && !decima::PersonOf(nullptr, movers), "nor a component without its entity");
    WhatHeWears(base);
    return 0;
}
