#include "decima/rain.h"

#include <windows.h>

#include <cmath>

#include "decima/memory.h"

namespace decima::rain {
namespace {

constexpr std::uintptr_t kWeather = 0x6F366C8, kTable = 0x33A6D48;  // of the executable: the world's weather, and the table of a DSWeatherSystem
constexpr std::uintptr_t kAmount = 0x1FC;                           // of it

}  // namespace

std::optional<float> Amount(std::uintptr_t image) noexcept {
    std::uintptr_t weather = 0, table = 0;
    float amount = 0;
    if (!image || !ReadMemory(image + kWeather, weather) || !weather || !ReadMemory(weather, table) || table != image + kTable ||
        !ReadMemory(weather + kAmount, amount) || !std::isfinite(amount)) return {};
    return amount;
}

std::optional<float> Amount() noexcept { return Amount(reinterpret_cast<std::uintptr_t>(GetModuleHandleW(nullptr))); }
bool Falls() noexcept { return Amount().value_or(0) > kFalls; }

}  // namespace decima::rain
