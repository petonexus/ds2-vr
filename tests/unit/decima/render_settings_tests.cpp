#include "decima/render_settings.h"
#include "decima/eye_records.h"

#include <cstdio>
#include <cstring>
#include <limits>

int main() {
    std::array<std::byte, 0xB00> renderer{};
    decima::EyeRecords pair{};
    auto set = pair.SourceSet();
    const auto* ptr = &set;
    std::memcpy(renderer.data() + 0x8F0, &ptr, sizeof ptr);
    constexpr std::array left{0, 0, 1720, 1440}, right{1720, 0, 3440, 1440};
    std::memcpy(pair.records[0].bytes.data() + 0x200, left.data(), sizeof left);
    std::memcpy(pair.records[1].bytes.data() + 0x200, right.data(), sizeof right);
    constexpr float selector = 1;
    constexpr std::array position{0.032, 1., 2.};
    constexpr std::array cell{101, -42, 7};
    constexpr float last = -0.064f;
    auto* second = pair.records[1].bytes.data();
    std::memcpy(second + 0x14, &selector, sizeof selector);
    std::memcpy(second + 0x430, position.data(), sizeof position);
    std::memcpy(second + 0x8C4, cell.data(), sizeof cell);
    std::memcpy(second + 0x220 + 48, &last, sizeof last);
    const auto copied = decima::ReadRenderOutput(renderer.data());
    if (!copied || copied->eyes[1].selector != selector || copied->eyes[1].translation != position ||
        copied->eyes[1].origin != cell || copied->eyes[1].matrix[12] != last ||
        copied->eyes[0].matrix[12] == last) return 8;
    if (!copied || copied->count != 2 || copied->first != left || copied->second != right) {
        std::puts("FAIL: inspect both view rectangles after the consumer returns");
        return 5;
    }
    set.count = 3;
    if (decima::ReadRenderOutput(renderer.data())) return 6;
    set.count = set.size = 1;
    const auto flat = decima::ReadRenderOutput(renderer.data());
    if (!flat || flat->first != left || flat->second != std::array<int, 4>{}) return 7;
    const int mode = 5;
    const float scale = 0.5f;
    const unsigned char modes[]{0, 3};
    std::memcpy(renderer.data() + 0x90, &mode, 4);
    std::memcpy(renderer.data() + 0x5D4, &scale, 4);
    renderer[0x9C8] = std::byte{1};
    const auto before = renderer;
    const decima::RenderSettings expected{mode, true, scale, {0, 3}};
    if (decima::ReadRenderSettings(renderer.data(), modes) != expected || before != renderer) {
        std::puts("FAIL: sample both modes, resolution and AA without modifying the active renderer");
        return 1;
    }
    if (decima::ReadRenderSettings(nullptr, modes) || decima::ReadRenderSettings(renderer.data(), nullptr) ||
        decima::ObserveRenderSettings(renderer.data())) return 2;
    renderer[0x9C8] = std::byte{2};
    if (decima::ReadRenderSettings(renderer.data(), modes)) return 3;
    renderer[0x9C8] = std::byte{0};
    const float nan = std::numeric_limits<float>::quiet_NaN();
    std::memcpy(renderer.data() + 0x5D4, &nan, 4);
    return decima::ReadRenderSettings(renderer.data(), modes) ? 4 : 0;
}
