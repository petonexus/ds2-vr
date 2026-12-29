#pragma once
#include <span>
#include <string>

#include "loader/host.h"
#include "loader/identify.h"

namespace ds2vr {

// Puts the mod in the game. Two of them exist, one per kind of version.dll: dll/player.cpp starts the mod that is linked
// in and turns VR on; live/run.cpp follows the builds of the mod's DLL and answers commands. Neither returns once the mod runs.
void RunMod(Host& host);

// The players' DLL only: a window that says that this version of the game is not one of `builds`, that nothing was changed,
// and what to do. Waits until it is closed; the game does not.
void TellUnknownGame(std::span<const Build> builds, const std::wstring& log);

}  // namespace ds2vr
