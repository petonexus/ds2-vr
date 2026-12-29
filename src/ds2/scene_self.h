// The player's own body in a scene, between the threads: the game's reads it, the one that draws says where the eyes stand, and the game's
// has the head left out while the eyes are in it.
#pragma once

#include <array>
#include <cstdint>
#include <optional>

#include "core/live.h"
#include "decima/player_meshes.h"
#include "decima/scene_body.h"
#include "ds2/scene_stand.h"

namespace ds2 {

// Within that of a head it is seen from inside: a film looks over a shoulder, and its small picture has no head in it. Around him it does (his
// test of 26 December 2026).
inline constexpr double kInsideHead = .5;

// Whether his head is to be left out, for eyes that stand there. It takes a little more to bring it back.
bool HeadInTheWay(const std::optional<decima::SceneBody>& body, const std::optional<std::array<double, 3>>& eyes, bool left_out);

// What the two threads know of him, and what follows from it. All of it changes under one lock, with a time that is read under it too.
class SceneSelf {
public:
    static constexpr std::uint64_t kFreshMs = 250;  // for a body that was read, and for a picture that was drawn
    static constexpr std::uint64_t kHoldMs = 100;   // a pose that could not be read has the one before, once, until that one is this old
    struct View {
        SceneWay seen = SceneWay::Flat;
        std::array<double, 3> camera{}, eyes{};  // of the film, and his own as the headset has them
        std::uint64_t at = 0;
    };

    // The way that is wanted now. In the window nobody stands in a head, whatever the last picture around him says.
    void Want(SceneWay way);
    // A picture with depth was drawn like this.
    void Show(const View& view);
    // The game's own picture went out in place of a pair, from the film's camera: his head is in it again, at once.
    void Fall();
    void Read(std::optional<decima::SceneBody> body, std::uint64_t now);

    std::optional<decima::SceneBody> Body(std::uint64_t now) const;
    const std::optional<View>& view() const { return view_; }
    const void* headless() const { return headless_; }  // the player whose head is to be left out

private:
    SceneWay way_ = SceneWay::Flat;
    std::optional<decima::SceneBody> body_;
    std::uint64_t pose_at_ = 0;  // when its trunk was read, which for a held one is the time of the reading before
    std::optional<View> view_;
    const void* headless_ = nullptr;
};

// With the mod: the hair of his head goes with it. Without that place in the game it stays, and the log says so.
void StartSceneSelf(const live::Host& host);
// On the game's thread, once per frame of a scene that is wanted that way, and `Flat` for none.
void SampleSceneBody(const live::Host& host, SceneWay way, std::uint64_t now);
void ForgetSceneBody() noexcept;

// From the thread that draws, with each picture of a scene: how it is seen now, the film's camera, and where his eyes are.
void NoteSceneView(SceneWay seen, const std::array<double, 3>& camera, const std::array<double, 3>& eyes);
void NoteOwnView();  // the game's own picture, whatever pair was tried before it
std::optional<decima::SceneBody> LastSceneBody();

// What is to be left out of the player's model: all but his hands of `hands_only`, when there is one, or his head in a scene.
struct LeftOut {
    const void* player = nullptr;
    std::optional<decima::GloveMeshes> meshes;
};
LeftOut PartsToLeaveOut(const void* hands_only, const void* model, const decima::PlayerMeshTables& tables, decima::GloveReport* report,
                        const std::bitset<decima::GloveMeshes::kCapacity>& forced);

}  // namespace ds2
