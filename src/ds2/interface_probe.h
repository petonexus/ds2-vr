// A look at the textures of the game's 3D interface, to tell whether the coarse hologram in the middle of the view is one of
// them: at what size the game makes each, and by which scale. It only records.
#pragma once

#include <cstddef>
#include <cstdint>
#include <mutex>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "core/live.h"
#include "decima/interface_3d.h"

namespace ds2 {

// The textures asked for since the probe was started. Of each kind, defined by its sizes and its scale, it keeps how often.
class InterfaceLog {
public:
    static constexpr std::size_t kKinds = 8;  // the oldest kind is given up first

    void Clear();
    void Note(const decima::InterfaceTarget& target);
    void NoteUnread();  // a call whose component could not be read
    // `armed` and the default scale as they are now, then `calls`, `unread` and `textures`, oldest first: one line of JSON.
    std::string Json(bool armed, std::optional<float> default_scale) const;

private:
    struct Kind {
        decima::InterfaceTarget target;
        std::uint64_t count;
    };
    mutable std::mutex lock_;
    std::uint64_t calls_ = 0, unread_ = 0;
    std::vector<Kind> kinds_;
};

// Hooks the function that makes the textures, if this build has it. Nothing is recorded until `ui3d start`.
void StartInterfaceProbe(const live::Host& host);
void StopInterfaceProbe();
// `ui3d` answers what was seen since `ui3d start`, which begins from nothing; `ui3d stop` stops recording and keeps it. The
// game makes a texture when its entity comes to the world, so start before the scene loads or the panel comes near.
// One line of JSON. False for any other request.
bool InterfaceProbeCommand(std::string_view request, char* answer, std::size_t size);

}  // namespace ds2
