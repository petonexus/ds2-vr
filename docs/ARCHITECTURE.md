# Architecture

[Documentation](README.md) · [Source map](BUILD.md#source-map) · [Choose a check](BUILD.md#choosing-a-check)

The mod runs inside the game. The [Player](../tools/player) installs and launches it. The [Dev launcher](../tools/launcher) manages development settings and supervised tests. Both launchers run outside the game.

## Where to make a change

| What you noticed | Start here | Check the change |
| --- | --- | --- |
| The stick turns twice | [Snap turn rule](../src/core/snap_turn.h) and its [caller](../src/core/body.cpp) | [Snap turn tests](../tests/unit/core/snap_turn_tests.cpp) run [without the game](../README.md#build-and-test). |
| A hand gesture fails in a menu | [Follow the input](#follow-a-gesture) from the controller to the command | [Ear gesture tests](../tests/unit/core/ear_pad_tests.cpp) use synthetic poses in the Windows build. |
| The view looks wrong in one eye | [Eye poses](../src/core/eyes.h), [projection](../src/core/projection.h) and [rendering](../src/render) | Start with [projection tests](../tests/unit/core/projection_tests.cpp). Check both eyes in the affected view before drawing conclusions about comfort. |
| A setting resets or a label is wrong | [Interface text and settings](#interface-text-and-settings) | Compare [native defaults](../tests/unit/core/fit_tests.cpp) and [Dev settings tests](../tools/tests/test_launcher_fit.py). Check both languages. |

## Follow a gesture

Consider a menu where moving the stick beside the ear should send a D-pad direction.

1. [OpenXR bindings](../src/xr/touch_profile.cpp) map controller inputs. [BodyFeed](../src/xr/body_feed.cpp) passes the head pose, hand positions and current menu state to `ears_.Update` before walking and turning read the sticks.
2. [EarPad](../src/core/ear_pad.cpp) decides when the stick acts as a directional pad. Check the [tests](../tests/unit/core/ear_pad_tests.cpp) for a held stick, centering and a fresh push. Preserve normal movement away from the ear.
3. If the command works but the player cannot read a choice, investigate the image separately. Use the [worked example](DEVELOPMENT.md#worked-example) to distinguish the two reports.

## Dependencies

The order below is an **include rule**. A layer may use itself and earlier layers. For example, `xr` can include `core/pose.h`, while `core` has no dependency on OpenXR. [The layer checker](../tools/limits.py) enforces this order.

| Layer | Owns | Keep out |
| --- | --- | --- |
| 1. [core](../src/core) | Portable C++ math, timing, settings and gestures | Windows, graphics APIs and game types |
| 2. [xr](../src/xr) | OpenXR sessions, controllers, haptics and graphics binding | Game engine types |
| 3. [render](../src/render) | Direct3D 12 drawing, Streamline and eye images | Game-specific decisions |
| 4. [decima](../src/decima) | Engine types, coordinates and version-specific data | Gameplay policy |
| 5. [ds2](../src/ds2) | Camera, hands, interactions, image profiles and the VR panel | Raw addresses |
| 6. [loader](../src/loader) | Module startup, compatibility checks and host services | Gameplay decisions |

Use paths relative to `src/`. [Pose math](../src/core/pose.h) uses meters and right-handed OpenXR axes (+X right, +Y up, −Z forward). Convert engine coordinates at the boundary. Check [game.toml](../game.toml) and the [build-specific reference](hooks/1.10.89.0.md) together when reviewing game compatibility.

## Interface text and settings

A saved language wins. Otherwise the Windows display language selects Brazilian Portuguese for Portuguese locales and English for all others, including detection failures. Changing the browser language does not override a saved choice.

| Change | Keep these together |
| --- | --- |
| Setting name, range or default | [Native settings](../src/core/fit.cpp) and [Dev settings](../tools/launcher/fit.py) |
| Player or Dev text | [Player page](../tools/player/player.html), [Player script](../tools/player/player.js), [Dev page](../tools/launcher/page.html) and [Portuguese Dev text](../tools/launcher/ui_pt_br.json) |
| Control instructions | [English control table](LIVE.md#control-table), [Portuguese panel text](../src/ds2/panel_copy.cpp) and [illustration keys](../src/core/control_pictures.cpp). See [editing the guide](LIVE.md#editing-the-guide). |

## Player and development

Normal play uses [regular saves](SAVES.md). Use synthetic inputs for automated tests. Keep private test data in the external `lab_dir` from [local.toml](../local.example.toml). The checked-in [lab/](../lab) folder contains source code and stays in the repository.

For packaging, see [Player and Dev](BUILD.md#player-and-dev). For a text-only change, see the [Player checklist](../.agents/skills/ds2-vr-player/SKILL.md).
