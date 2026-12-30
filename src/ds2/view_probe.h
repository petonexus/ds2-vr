// Development command to sample the renderer's incoming view without changing it.
#pragma once

#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>

#include "core/live.h"
#include "decima/camera_look.h"
#include "decima/view_source.h"
#include "ds2/main_view_watch.h"
#include "ds2/scene_lens.h"
#include "ds2/view_report.h"

namespace ds2 {

bool ViewProbeCommand(const live::Host& host, std::string_view request, char* answer, std::size_t size);
void SampleHeadContext();
// How the main camera of the latest frame was made. Needs the running view build observation.
std::optional<views::Construction> MainCamera(std::uint64_t now);
// The same camera before any tracked head.
inline std::optional<decima::ViewFrustum> NeutralCamera(std::uint64_t now) {
    const auto made = MainCamera(now);
    return !made ? std::nullopt : made->neutral ? made->neutral : made->input;
}
// Where the tracked head looks now, in the neutral view of the latest frame. Empty while no head moves the view.
std::optional<decima::CameraLook> WantedLook(std::uint64_t now);
struct TrackedHeadLease {
    std::uint64_t id;
    std::uintptr_t service;
    bool operator==(const TrackedHeadLease&) const = default;
};
// Only a fresh, named tracking pose while the exact native camera service is still forced to first person.
std::optional<TrackedHeadLease> ReadTrackedHeadLease(std::uint64_t now);
// Both cameras belong to a single pair accepted by the renderer. A later poll of the top
// camera can land in another shot entirely. Keep the boundary available between polls.
struct SceneFrame {
    std::uint64_t pair = 0, ms = 0;
    bool cut = false, restart = false, window = false;
    float light = 1;
    std::array<double, 3> camera{}, eyes{};
    std::array<float, 3> forward{}, looks{};
    float up_z = 0, near_plane = 0;
};
struct SceneFrames {
    SceneFrame before{}, first{}, latest{};

    void Accept(const SceneFrame& frame) {
        if (frame.restart || !latest.pair) before = latest, first = frame;
        latest = frame;
    }
};
// The last run of pairs, when it was from the camera that the game holds: `view pair scene`. Nothing after one of his own.
struct SceneRun {
    SceneView view;
    bool around;                // the last pair stood all around him, and not on the big screen
    std::array<double, 3> at;   // and then where he stands, and what he and his head face there
    std::array<float, 3> faces, looks;
    bool requested, restoring;  // restoring: the renderer is on its way back to the game's own picture
    std::uint64_t pairs;
    std::string_view ended;  // why the last run ended, once it is not requested
    std::uint64_t run = 0;
    SceneFrames frames{};
};
std::optional<SceneRun> LastSceneRun();
// Drain the observations under the same lock. Only the poll turns a camera sample into a log line.
struct ViewChanges {
    std::string profile;
    std::optional<MainViewSample> refused;
    std::optional<std::uint64_t> first_retry_ms;
};
ViewChanges TakeViewChanges();
// A pair is asked for, or the renderer's settings are still on their way back after one. From any thread.
bool PairHolds() noexcept;
// Where the host can draw two views, gives the renderer back to the game's own if the version before died with them on.
void StartViewProbe(const live::Host& host);
void StopViewProbe();

}  // namespace ds2
