# Architecture

The Windows mod runs inside the 64-bit game process. The Player and the development tools run outside it. Start with the [Windows guide](BUILD.md) for setup and the [standalone suites](../README.md#build-and-test) for portable changes.

## Dependencies

Each layer can include its own headers and the layers to its left. Use paths relative to `src/`, for example `#include "core/pose.h"`.

`core` ← `xr` ← `render` ← `decima` ← `ds2` ← `loader`

| Layer | Responsibility | Keep out |
| --- | --- | --- |
| [core](../src/core) | Pose math, timing, settings, turning and gesture recognition | Windows, graphics APIs, game types |
| [xr](../src/xr) | OpenXR sessions, controllers, haptics and graphics binding | Engine and gameplay rules |
| [render](../src/render) | Direct3D 12 drawing, Streamline integration and eye images | Game-specific decisions |
| [decima](../src/decima) | Engine types, coordinates, offsets and signatures | Gameplay policy |
| [ds2](../src/ds2) | Camera, hands, interactions, image profiles and the VR panel | Raw addresses |
| [loader](../src/loader) | Module startup, compatibility checks and host services | Gameplay decisions |

Engine coordinates are converted at the boundary. Pose math uses meters and right-handed OpenXR axes with +X right, +Y up and −Z forward. Keep game-version assumptions in [game.toml](../game.toml) and the corresponding engine definitions.

## Player and development

The [Player](../tools/player) manages installation of the mod in the game folder. Normal play uses the player's existing progress. The [developer launcher](../tools/launcher) coordinates supervised trials with separate configuration and test data. Read [game progress and test data](SAVES.md) before trying a build.

The [lab source tree](../lab) holds code used by the project. The external work directory in [local.toml](../local.example.toml) holds private files such as build output, scene data and captures. Keep these locations separate.

## Interface text and settings

The Windows display language selects Brazilian Portuguese for Portuguese locales. English is the fallback, including when no language is detected. A saved profile takes priority. The browser receives the interface language from the local launcher, so its preferred web language does not change a saved selection.

The [settings table](../src/core/fit.cpp) and [Dev settings](../tools/launcher/fit.py) share keys, limits and defaults. The [VR panel](../src/ds2/panel_copy.cpp) and [Dev translations](../tools/launcher/ui_pt_br.json) supply Brazilian Portuguese copy. The [Player page](../tools/player/player.html) and [Player script](../tools/player/player.js) include both languages. The English control table is compiled from [LIVE.md](LIVE.md). Keep its first column stable so illustrations and translations still match.

## Where to make a change

For a change to an interaction, start with the decision in the smallest relevant layer. A stick threshold can be tested with synthetic values. A change to a menu also needs a check of focus and controller behavior. A change to eye images needs observations from both eyes. Use the [control table](LIVE.md) for the instructions displayed inside VR.
