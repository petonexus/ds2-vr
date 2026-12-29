// The places of the game that say whether the player explores in first person with no menu open.
#pragma once

#include "core/live.h"

namespace ds2 {

struct SceneSites {
    void *setter, *getter, *menu_ui, *menu_update;
};

inline SceneSites ResolveSceneSites(const live::Host& host) {
    return {host.place("DSCameraService SetEnableForceSubjectiveCameraMode, implementation"),
            host.place("DSCameraService IsForceSubjectiveCamera, implementation"),
            host.place("DSUISplashScreenMenuFunction title UI load"),
            host.place("DSUIRootMenuController update")};
}

inline bool HasSceneSites(const SceneSites& sites) {
    return sites.setter && sites.getter && sites.menu_ui && sites.menu_update;
}

}  // namespace ds2
