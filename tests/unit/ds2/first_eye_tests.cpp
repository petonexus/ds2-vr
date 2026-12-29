// The eye that is drawn first of the pair to come, told before the pair exists.
#include "ds2/eyes.h"
#include "ds2/one_eye.h"

#include <windows.h>

#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>

namespace {

using Rect = std::array<std::int32_t, 4>;

void Check(bool ok, const char* why) {
    if (ok) return;
    std::fprintf(stderr, "first eye: %s\n", why);
    std::exit(1);
}

template <class T>
void Put(void* base, std::size_t offset, const T& data) { std::memcpy(static_cast<std::byte*>(base) + offset, &data, sizeof data); }

bool SetCamera(void* camera, const void* frustum) {
    std::memcpy(camera, frustum, 0x60);
    std::array<float, 24> planes{};
    for (std::size_t i = 0; i < planes.size(); i += 4) planes[i] = 1;
    Put(camera, 0x60, planes);
    Put(camera, 0xC0, 6);
    std::array<float, 16> projection{};
    projection[0] = projection[5] = projection[10] = projection[11] = projection[15] = 1;
    Put(camera, 0x110, projection);
    Put(camera, 0x1A0, projection);
    return true;
}

void MakeRecord(void* record, const void* camera, const void* viewport) {
    std::memcpy(static_cast<std::byte*>(record) + 0x20, camera, 0x1E0);
    Rect rect;
    std::memcpy(&rect, viewport, sizeof rect);
    Put(record, 0x200, rect);
}

}  // namespace

int main() {
    SetEnvironmentVariableW(L"DS2VR_ONE_EYE", L"1");
    SetEnvironmentVariableW(L"DS2VR_OWN_FRAMES", L"1");
    const ds2::EyeLens lens{{{{-1.38f, 1.38f, -1.5f, 1}, {-1.38f, 1.38f, -1.5f, 1}}}, .064f};
    const decima::ViewFrustum head{{0, 0, 1.6}, {1, 0, 0}, {0, 1, 0}, {0, 0, 1}, .05f, 10000, .0206f, -.0206f, -.0493f, .0493f, 0};
    alignas(16) decima::EyeRecord game;
    game.bytes.fill(std::byte{});
    const Rect whole{0, 0, 3584, 2016};
    Put(game.bytes.data(), 0x200, whole);
    const decima::EyeSourceSet set{1, 1, &game, 1, 0};
    const decima::EyeRecordBuilders builders{&SetCamera, &MakeRecord};
    ds2::SetEyeLens(lens);

    const auto first = ds2::FirstEyeOf(head, lens);
    Check(first && !first->alone && first->view.position[0] > 0, "the right one of a pair with both");

    // Pairs as the renderer gets them, each foretold.
    std::optional<decima::EyeRecords> last;
    int missed = 0, single = 0;
    ds2::one_eye::Ready(true);
    for (int i = 0; i < 16; ++i) {
        const auto prior = ds2::one_eye::Counted();
        const auto told = ds2::FirstEyeOf(head, lens);
        const auto before = told ? decima::BuildFirstRecord(&game, *told, builders) : std::nullopt;
        last = ds2::MakeEyes(&set, head, builders, whole, 0, last ? &*last : nullptr);
        Check(before && last, "both are built");
        const auto pending = ds2::one_eye::Counted();
        Check(pending.single == prior.single && pending.both == prior.both, "building the records does not submit a pair");
        const auto sent = ds2::one_eye::Sent(*last);
        const auto after = ds2::one_eye::Counted();
        Check(after.views == sent.count && after.single == prior.single + (sent.count == 1) && after.both == prior.both + (sent.count == 2), "count the actual views sent");
        single += sent.count == 1;
        const auto wide = decima::ReadProducedCamera(before->bytes.data()), drawn = decima::ReadProducedCamera(sent.records);
        Check(wide && drawn, "and can be read");
        missed += !(wide->viewport == drawn->viewport && wide->camera.frustum == drawn->camera.frustum);
    }
    Check(single >= 8, "the game draws one eye at a time here");
    Check(missed <= 1, "what was told is what the renderer gets first, but for the pair in which one eye begins");

    // Then the game takes the camera for a terminal, with a lens of its own. Both eyes are drawn, whatever the form was.
    ds2::EyeLens shot = lens;
    shot.separation = .012f, shot.own_near = true;
    auto held = head;
    held.near_plane = .1f, held.left *= 2, held.right *= 2, held.top *= 2, held.bottom *= 2;
    for (int i = 0; i < 4; ++i) {
        const auto prior = ds2::one_eye::Counted();
        auto pair = ds2::MakeSceneEyes(&set, held, shot, builders, last ? &*last : nullptr);
        Check(pair.has_value(), "the pair of a held camera is built");
        Check(ds2::one_eye::Sent(*pair).count == 2, "and drawn with both eyes");
        const auto after = ds2::one_eye::Counted();
        Check(after.views == 2 && after.single == prior.single && after.both == prior.both + 1 && !std::strcmp(after.why, "scene camera"),
              "the scene bypasses the choice but still sends two views");
        // The right eye is the first record of a pair.
        const auto right = decima::ReadProducedCamera(pair->records[0].bytes.data()), left = decima::ReadProducedCamera(pair->records[1].bytes.data());
        Check(left && right && left->camera.frustum.near_plane == .1f && std::abs(right->camera.frustum.position[0] - left->camera.frustum.position[0] - .012) < 1e-5,
              "from as near as the game's camera, as far apart as the shot asks");
        last = pair;
    }
    ds2::one_eye::Drew(0);
    Check(ds2::one_eye::Counted().views == 0, "a flat frame does not claim the last pair's views");

    // Back inside a scene: keep the shot's near plane and the headset's lens, even as he boards and the shot cuts.
    ds2::EyeLens around = lens;
    around.own_near = true;
    for (int i = 0; i < 28; ++i) {
        if (i % 14 == 0) last.reset();
        if (i == 8) ds2::one_eye::Riding(true);
        if (i == 23) ds2::one_eye::Riding(false);
        held.position[1] += .25;
        last = ds2::MakeSceneEyes(&set, held, around, builders, last ? &*last : nullptr, whole[2] - whole[0]);
        Check(last.has_value(), "the pair of an immersive scene is built");
        const auto sent = ds2::one_eye::Sent(*last);
        const bool starts = i % 14 < 4;
        Check(sent.count == (starts ? 2 : 1), "after each cut only the first four pairs need both eyes in an immersive scene");
        const auto drawn = decima::ReadProducedCamera(sent.records);
        Check(drawn && drawn->camera.frustum.near_plane == held.near_plane &&
              std::abs(drawn->camera.frustum.position[0] - (starts || i % 2 ? .032 : -.032)) < 1e-5,
              "the eyes take turns at the headset's separation and the film's near plane");
    }
}
