// The haze of each eye takes no history of the other's: what is changed, when, and what is left alone.
#include "decima/haze.h"

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <vector>
#include <cmath>

#include "decima/cull_history.h"

namespace {

void Check(bool ok, const char* why) {
    if (ok) return;
    std::fprintf(stderr, "haze: %s\n", why);
    std::exit(1);
}

constexpr std::size_t kStamp = 0x74, kViewIndex = 0x89C;  // of the state, and of a view's context

struct View {
    std::vector<std::byte> state = std::vector<std::byte>(0x100), context = std::vector<std::byte>(0x900);
    View(std::uint32_t stamp, std::int32_t index) {
        std::memcpy(state.data() + kStamp, &stamp, sizeof stamp);
        std::memcpy(context.data() + kViewIndex, &index, sizeof index);
    }
    std::uint32_t stamp() const {
        std::uint32_t value;
        std::memcpy(&value, state.data() + kStamp, sizeof value);
        return value;
    }
};

void Stamps() {
    using decima::haze::StaleStamp;
    Check(StaleStamp(41, 42) == 40u, "a stamp of the frame before is a history: it becomes one that is not");
    Check(!StaleStamp(42, 42), "a stamp of this frame is left alone: the other eye has blended already");
    Check(!StaleStamp(7, 42), "an old stamp is no history, and is left alone");
    Check(StaleStamp(0, 1) == 0xFFFFFFFFu, "and so at the first frames, where the counter turns over");
}

void FirstEyeOnly() {
    const std::uint32_t frame = 42;
    View first(41, 0);
    Check(decima::haze::ForgetOtherEye(first.state.data(), first.context.data(), &frame) && first.stamp() == 40,
          "the first eye's blend finds no history of the frame before");
    View second(41, 1);
    Check(!decima::haze::ForgetOtherEye(second.state.data(), second.context.data(), &frame) && second.stamp() == 41,
          "the second eye's is left as the game has it");
    View now(42, 0);
    Check(!decima::haze::ForgetOtherEye(now.state.data(), now.context.data(), &frame) && now.stamp() == 42,
          "a stamp of this frame is not touched");
    Check(!decima::haze::ForgetOtherEye(first.state.data(), first.context.data(), nullptr), "nor anything without a frame counter");
    Check(!decima::haze::ForgetOtherEye(nullptr, first.context.data(), &frame), "nor without a state");
}

void Weather() {
    using namespace decima::haze;
    constexpr auto first = decima::cull::kContextsInRenderer;
    constexpr auto second = first + decima::cull::kViewStride;
    std::vector<std::byte> renderer(second + sizeof(WeatherView));
    std::array<std::byte, 0x100> state{};
    const void* weather = state.data();
    const std::uint32_t frame = 52, context_frame = 114;
    const float delta = 1.0f / 45;
    for (auto eye : {first, second}) {
        auto* view = renderer.data() + eye;
        std::memset(view, 0x6A, sizeof(WeatherView));
        const std::int32_t index = eye == first ? 0 : 1;
        std::memcpy(view + 0x89C, &index, sizeof index);
        std::memcpy(view, &context_frame, sizeof context_frame);
        std::memcpy(view + 0x14, &delta, sizeof delta);
        std::memcpy(view + 0x8D8, &weather, sizeof weather);
    }
    const auto view = renderer.data() + second;
    const auto a = WeatherStepOf(renderer.data(), renderer.data() + first, state.data(), &frame);
    const auto b = WeatherStepOf(renderer.data(), view, state.data(), &frame);
    Check(a && b && SameWeatherFrame(*a, *b), "the same native, context and weather frame has both eyes");
    Check(!SameWeatherFrame(*b, *a), "a secondary step cannot authorize the first eye");
    auto different = *b;
    ++different.frame;
    Check(!SameWeatherFrame(*a, different), "refuse another native frame");
    different = *b;
    ++different.context_frame;
    Check(!SameWeatherFrame(*a, different), "refuse another context frame");
    different = *b;
    different.delta /= 2;
    Check(!SameWeatherFrame(*a, different), "refuse a different native delta");
    different = *b;
    different.weather = nullptr;
    Check(!SameWeatherFrame(*a, different), "refuse different weather parameters");
    different = *b;
    different.state = nullptr;
    Check(!SameWeatherFrame(*a, different), "refuse a different state");
    different = *b;
    ++different.slot;
    Check(!SameWeatherFrame(*a, different), "refuse another type of render context");
    WeatherView copied;
    Check(CopyWithoutWeatherAdvance(*b, copied), "the secondary pass gets a private context");
    auto original = copied.bytes;
    const float zero = 0;
    Check(std::memcmp(copied.bytes.data() + 0x14, &zero, sizeof zero) == 0, "the private phase step is zero");
    std::memcpy(original.data() + 0x14, &delta, sizeof delta);
    Check(std::memcmp(original.data(), view, original.size()) == 0, "every source byte remains unchanged");
    std::memcpy(view, &frame, sizeof frame);
    Check(!CopyWithoutWeatherAdvance(*b, copied), "a replaced native context cannot be reused");
    const WeatherPhase known{.25f, .5f, .75f, .125f, .25f, .5f, .75f, .125f,
                             .375f, .5f, .75f, .125f, .375f, .5f, .75f, .125f};
    std::memcpy(state.data() + 0xA0, &known, sizeof known);
    Check(WeatherPhaseOf(state.data()) == known, "the four native weather vectors are observed together");
    std::memcpy(view, &context_frame, sizeof context_frame);
    WeatherPair pair;
    WeatherPhase initial{};
    const auto shared = [&]() { return pair.Share(*b, known, 3, &frame, copied); };
    Check(!shared(), "a secondary eye alone must keep advancing");
    pair.Advanced(*a, initial, known, 3);
    Check(shared() && !shared(), "one advance can supply only one matching second eye");
    pair.Advanced(*a, known, known, 3);
    Check(!shared(), "never hold an animation which did not advance");
    pair.Advanced(*a, initial, known, 3);
    pair.Forget();
    Check(!shared(), "a pause or menu ends the current pair");
    pair.Advanced(*a, initial, known, 2);
    Check(!shared(), "renderer teardown separates epochs");
    pair.Advanced(*a, initial, known, 3);
    Check(!pair.Share(*b, initial, 3, &frame, copied) && !shared(), "a changed phase breaks the match permanently");
    pair.Advanced(*a, initial, known, 3);
    const auto next = frame + 1;
    Check(!pair.Share(*b, known, 3, &next, copied), "a newer render frame precludes sharing");
    pair.Advanced(*a, initial, known, 3);
    std::memcpy(view, &next, sizeof next);
    Check(!shared(), "confirm the copied context after observing the state");
    std::memcpy(view, &context_frame, sizeof context_frame);
    pair.Advanced(*a, initial, known, 3);
    auto displaced = *b;
    displaced.state = renderer.data();
    Check(!pair.Share(displaced, known, 3, &frame, copied), "the other fog source retains its own clock");
    pair.Advanced(*a, initial, known, 3);
    std::memcpy(state.data() + 0xA0, &initial, sizeof initial);
    Check(!shared(), "a concurrent advance in another view cannot suppress this one");
    // A complete synthetic cycle. Neither native view, weather parameters nor frame serial may be modified.
    float phase = 0;
    for (unsigned count = 0; count < 450; ++count) {
        auto start = initial;
        start.fill(phase);
        auto finish = start;
        phase += delta;
        phase -= std::floor(phase);
        finish.fill(phase);
        auto left = *a, right = *b;
        left.frame = right.frame = frame + count;
        std::memcpy(state.data() + 0xA0, &finish, sizeof finish);
        pair.Advanced(left, start, finish, 3);
        Check(pair.Share(right, finish, 3, &right.frame, copied), "both eyes use a single elapsed interval");
        float seen = 1;
        std::memcpy(&seen, copied.bytes.data() + 0x14, sizeof seen);
        Check(!seen && !std::memcmp(view + 0x14, &delta, sizeof delta), "only the local copy has consumed time");
    }
}

}  // namespace

int main() {
    Stamps();
    FirstEyeOnly();
    Weather();
    std::puts("haze: all passed");
}
