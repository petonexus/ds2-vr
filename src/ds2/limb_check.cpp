#include "ds2/limb_check.h"

#include <DirectXPackedVector.h>

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <limits>
#include <mutex>

#include "core/json.h"
#include "ds2/drawn_body.h"

namespace ds2 {
namespace {

constexpr UINT64 kStep = D3D12_TEXTURE_DATA_PLACEMENT_ALIGNMENT;
std::mutex g_lock;
core::LimbTies g_ties;
std::array<float, 256> g_misses{};  // pixels, of the last points of an arm
std::uint64_t g_missed = 0, g_pointed = 0;  // points that showed the arm, and all that were asked for

struct Shown {
    float distance = 0;
    UINT x = 0, y = 0;
};
std::optional<Shown> Where(const core::WorldPlace& at, const render::BuildEye& eye, UINT width, UINT height) {
    double right = 0, up = 0, ahead = 0;
    for (std::size_t i = 0; i < 3; ++i) {
        const double way = at[i] - eye.position[i];
        right += way * eye.right[i], up += way * eye.up[i], ahead += way * eye.forward[i];
    }
    if (!(ahead > .1)) return {};
    const double x = (right / ahead - eye.drawn[0]) / (eye.drawn[1] - eye.drawn[0]), y = (eye.drawn[3] - up / ahead) / (eye.drawn[3] - eye.drawn[2]);
    if (!(x >= 0 && x < 1 && y >= 0 && y < 1)) return {};
    return Shown{static_cast<float>(ahead), static_cast<UINT>(x * width), static_cast<UINT>(y * height)};
}

core::Vec3 Direction(const std::array<double, 3>& a) { return {static_cast<float>(a[0]), static_cast<float>(a[1]), static_cast<float>(a[2])}; }

}  // namespace

std::optional<float> MissOf(const LimbPoint& point, float depth, std::array<float, 2> motion) {
    const auto &eye = point.eye, &before = point.before;
    const float distance = eye.near_plane / std::max(depth, 1e-9f);
    const float right = eye.drawn[0] + (eye.drawn[1] - eye.drawn[0]) * point.at[0], up = eye.drawn[3] - (eye.drawn[3] - eye.drawn[2]) * point.at[1];
    const auto here = (Direction(eye.right) * right + Direction(eye.up) * up + Direction(eye.forward)) * distance;
    if (!(core::OffLimb(point.moves, here) < 0)) return {};
    const core::Vec3 aside{static_cast<float>(eye.position[0] - before.position[0]), static_cast<float>(eye.position[1] - before.position[1]),
                           static_cast<float>(eye.position[2] - before.position[2])};
    const auto there = core::WithLimb(point.moves, here) + aside;
    const float ahead = core::Dot(there, Direction(before.forward));
    if (!(ahead > .05f)) return {};
    const float x = (core::Dot(there, Direction(before.right)) / ahead - before.drawn[0]) / (before.drawn[1] - before.drawn[0]);
    const float y = (before.drawn[3] - core::Dot(there, Direction(before.up)) / ahead) / (before.drawn[3] - before.drawn[2]);
    const float off = std::hypot((x - point.at[0] + .5f * motion[0]) * point.size[0], (y - point.at[1] - .5f * motion[1]) * point.size[1]);
    return std::isfinite(off) ? std::optional(off) : std::nullopt;
}

std::optional<std::string> LimbCheck::Look(ID3D12GraphicsCommandList* list, const render::PairMotion& depth, const render::BuildFrame& frame) {
    if (!read_) {
        Microsoft::WRL::ComPtr<ID3D12Device> device;
        const D3D12_HEAP_PROPERTIES heap{D3D12_HEAP_TYPE_READBACK};
        const D3D12_RESOURCE_DESC buffer{D3D12_RESOURCE_DIMENSION_BUFFER, 0, kStep * kPlaces * kBehind, 1, 1, 1, DXGI_FORMAT_UNKNOWN, {1, 0}, D3D12_TEXTURE_LAYOUT_ROW_MAJOR,
                                         D3D12_RESOURCE_FLAG_NONE};
        if (FAILED(list->GetDevice(IID_PPV_ARGS(&device))) || FAILED(device->CreateCommittedResource(&heap, D3D12_HEAP_FLAG_NONE, &buffer,
                                                                                                    D3D12_RESOURCE_STATE_COPY_DEST, nullptr, IID_PPV_ARGS(&read_)))) return {};
    }
    turn_ = (turn_ + 1) % kBehind;
    auto& asked = asked_[turn_];
    const UINT64 from = kStep * kPlaces * turn_;
    if (asked.apart[0] > 0 || asked.apart[1] > 0) {  // of a picture that the card finished long ago
        void* data = nullptr;
        const D3D12_RANGE part{static_cast<SIZE_T>(from), static_cast<SIZE_T>(from + kStep * kPlaces)}, none{};
        if (SUCCEEDED(read_->Map(0, &part, &data))) {
            const std::lock_guard lock(g_lock);
            for (std::size_t side = 0; side < 2; ++side) {
                core::WristGaps gaps;
                for (std::size_t i = 0; i < gaps.size(); ++i) {
                    const std::size_t place = side * gaps.size() + i;
                    const float near_ = *reinterpret_cast<const float*>(static_cast<const std::byte*>(data) + from + kStep * place);
                    gaps[i] = asked.wrist[place] > 0 ? asked.wrist[place] - std::min(1000.f, asked.near_plane / std::max(near_, 1e-9f)) : std::numeric_limits<float>::quiet_NaN();
                }
                g_ties.Seen(gaps, asked.apart[side]);
            }
            const auto* bytes = static_cast<const std::byte*>(data) + from + kStep * kWrists;
            for (std::size_t i = 0; i < kPoints; ++i) {
                if (!asked.points[i]) continue;
                ++g_pointed;
                const auto* moved = reinterpret_cast<const DirectX::PackedVector::HALF*>(bytes + kStep * (2 * i + 1));
                const std::array motion{DirectX::PackedVector::XMConvertHalfToFloat(moved[0]), DirectX::PackedVector::XMConvertHalfToFloat(moved[1])};
                if (const auto miss = MissOf(*asked.points[i], *reinterpret_cast<const float*>(bytes + kStep * 2 * i), motion)) g_misses[g_missed++ % g_misses.size()] = *miss;
            }
            read_->Unmap(0, &none);
        }
    }

    asked = {};
    const auto& eye = frame.eyes[frame.drawn[0] ? 0 : 1];  // a single one stands in the left half, as the left one of both does
    asked.near_plane = eye.near_plane;
    const auto copy = [&](ID3D12Resource* texture, DXGI_FORMAT format, std::size_t place, const Shown& at) {
        D3D12_TEXTURE_COPY_LOCATION to{read_.Get(), D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT}, source{texture, D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX};
        to.PlacedFootprint = {from + kStep * place, {format, 1, 1, 1, D3D12_TEXTURE_DATA_PITCH_ALIGNMENT}};
        const D3D12_BOX box{at.x, at.y, 0, at.x + 1, at.y + 1, 1};
        list->CopyTextureRegion(&to, 0, 0, 0, &source, &box);
    };
    const auto tie = TieOfLimbs();
    const auto now = tie ? LimbsOf(frame.serial, *tie) : core::LimbsPosed{}, then = tie ? LimbsOf(frame.serial - 1, *tie) : core::LimbsPosed{};
    std::array<core::LimbsPosed, core::kLimbTies.size()> limbs;
    for (std::size_t i = 0; i < limbs.size(); ++i) limbs[i] = LimbsOf(frame.serial, core::kLimbTies[i]);
    for (std::size_t side = 0; side < 2; ++side) {
        if (!std::ranges::all_of(limbs, [&](const auto& one) { return one[side].has_value(); })) continue;
        float apart = 0;
        for (const auto& one : limbs) {
            const auto &a = one[side]->joints[2], &b = limbs[0][side]->joints[2];
            apart = std::max(apart, static_cast<float>(std::hypot(a[0] - b[0], a[1] - b[1], a[2] - b[2])));
        }
        if (!(apart >= .03f)) continue;
        asked.apart[side] = apart;
        for (std::size_t i = 0; i < limbs.size(); ++i) {
            const auto at = Where(limbs[i][side]->joints[2], eye, depth.width, depth.height);
            if (!at) continue;
            const std::size_t place = side * limbs.size() + i;
            asked.wrist[place] = at->distance;
            copy(depth.depth.Get(), DXGI_FORMAT_R32_FLOAT, place, *at);
        }
        const auto& lead = frame.leads[frame.drawn[0] ? 0 : 1];
        const auto moves = lead && now[side] && then[side] ? core::Between(*now[side], *then[side], eye.position) : std::nullopt;
        if (!moves) continue;
        const auto& joints = now[side]->joints;
        const core::WorldPlace middle{(joints[1][0] + joints[2][0]) / 2, (joints[1][1] + joints[2][1]) / 2, (joints[1][2] + joints[2][2]) / 2};
        for (std::size_t i = 0; i < 3; ++i) {
            const auto at = Where(i == 0 ? middle : joints[i + 1], eye, depth.width, depth.height);
            if (!at) continue;
            const std::array size{static_cast<float>(depth.width), static_cast<float>(depth.height)};
            const std::size_t point = 3 * side + i;
            asked.points[point] = LimbPoint{eye, lead->eye, *moves, {(at->x + .5f) / size[0], (at->y + .5f) / size[1]}, size};
            copy(depth.depth.Get(), DXGI_FORMAT_R32_FLOAT, kWrists + 2 * point, *at);
            copy(depth.motion.Get(), DXGI_FORMAT_R16G16_FLOAT, kWrists + 2 * point + 1, *at);
        }
    }

    const std::lock_guard lock(g_lock);
    const auto best = g_ties.Best();
    if (best == told_) return {};
    told_ = best;
    if (!best) return "VR: the arms in the pictures fit none of the poses";
    const auto [pose, body] = core::kLimbTies[*best];
    return "VR: the pictures show the arms of " + std::to_string(pose) + " and the body of " + std::to_string(body) + " updates before the newest, within " +
           std::to_string(std::lround(1000 * g_ties.off()[*best])) + " mm";
}

std::optional<core::LimbTie> TieOfLimbs() {
    const std::lock_guard lock(g_lock);
    const auto best = g_ties.Best();
    return best ? std::optional(core::kLimbTies[*best]) : std::nullopt;
}

// p95_px: of the last 256 points that showed the arm, how far the known move is off from the game's own motion. `points` of all `asked` ones showed it.
// off_mm: of each choice {arms, body}: 0 0, 1 1, 1 0, 2 2, 2 1, 3 3, 3 2. A choice that is wrong by one update stands out by some centimetres.
std::string LimbsReport() {
    const std::lock_guard lock(g_lock);
    std::string off;
    for (const float one : g_ties.off()) off += (off.empty() ? "[" : ", ") + std::to_string(std::lround(1000 * one));
    const auto best = g_ties.Best();
    const auto worst = std::lround(1000 * g_ties.worst());
    g_ties.ForgetWorst();
    auto misses = g_misses;
    const auto count = static_cast<std::ptrdiff_t>(std::min<std::uint64_t>(g_missed, misses.size()));
    std::sort(misses.begin(), misses.begin() + count);
    const auto share = [&](int percent) { return count ? misses[static_cast<std::size_t>(count * percent / 100)] : -1.f; };
    return core::Json().Add("arms", best ? core::kLimbTies[*best].pose : -1).Add("body", best ? core::kLimbTies[*best].body : -1).Add("seen", g_ties.seen())
        .Raw("off_mm", off + "]").Add("worst_mm", static_cast<int>(worst)).Add("uneven", UnevenPictures())
        .Add("median_px", share(50)).Add("p95_px", share(95)).Add("points", g_missed).Add("asked", g_pointed).Text();
}

}  // namespace ds2
