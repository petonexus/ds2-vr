# Third-party work

This file records the origin and use of third-party work. When adding a dependency, record its source, version or commit, author and license. The Player ZIP includes the license texts for bundled libraries in `NOTICES.txt`. Relative links below refer to the matching source tree.

| What | Source | Licence | Used in |
|---|---|---|---|
| Public description of the startup sequence and timing limitations, for comparison only. No mod files or code used | [No Intro 1.0.3](https://www.nexusmods.com/deathstranding2onthebeach/mods/48?tab=description) by djoole | None used | `docs/hooks/1.10.89.0.md` |
| [xr-sim](https://github.com/phunkaeg/xr-sim) at `435fc3bd`, built on each machine with our patch (D3D12 pictures, precise frame wait, what each controller was told to vibrate). The patch comes from the maintainer's `tocs-vr` (`tools/xrsim/patches`, commit `612c436ca`) | phunkaeg | MIT | `tools/xr-sim.patch` |
| [ccache 4.14.4](https://github.com/ccache/ccache/releases/tag/v4.14.4) at `e85c3432`, an optional local build cache | ccache contributors | GPL-3.0-or-later | `tools/machine.py` |
| [OpenXR SDK](https://github.com/KhronosGroup/OpenXR-SDK) 1.1.65: headers and loader, downloaded by CMake and linked in | Khronos Group | Apache-2.0 or MIT | `cmake/dependencies.cmake` |
| [SafetyHook 0.7.0](https://github.com/cursey/safetyhook/releases/tag/v0.7.0), downloaded by CMake and linked into the loader | cursey | [BSL-1.0](docs/licences/safetyhook-bsl.txt) | `src/loader/patch.cpp` |
| [Dear ImGui](https://github.com/ocornut/imgui) 1.93.1, which lays out and draws the panel in the headset: its core and Direct3D 12 renderer, downloaded by CMake and linked in | Omar Cornut and contributors | MIT | `cmake/dependencies.cmake`, `src/render/` |
| [Barlow Condensed](https://github.com/jpt/barlow) Light, Regular and Medium from [google/fonts](https://github.com/google/fonts/tree/cffbc424fcb5505f068e47bd9e0ee9c20e0d183b/ofl/barlowcondensed) at `cffbc424`, the panel's type, downloaded by CMake and built into the mod. Licence text in [docs/licences/barlow-ofl.txt](docs/licences/barlow-ofl.txt) | The Barlow Project Authors | OFL-1.1 | `cmake/dependencies.cmake`, `src/render/panel_fonts.h` |
| [Zydis](https://github.com/zyantific/zydis) and [Zycore-C](https://github.com/zyantific/zycore-c), bundled with SafetyHook 0.7.0 | zyantific, Florian Bernd, Joel Hoener and Mappa | MIT | `src/loader/patch.cpp` |
| A mod's DLL loaded from a copy, so a build never finds it in use, and everything undone when it goes. Ideas only; its code is all rights reserved and none was used | [BRIDGER](https://github.com/suidvandiewereld/BRIDGER) | None | `src/loader/live/` |
| Names and search patterns for 44 stereo sites, normalized with the original bytes, no replacement code | [flat-to-3d, two_views.hpp](https://github.com/iannitram/flat-to-3d/blob/bf5dce6cb7c2d0aa141137d8249dc5cdb855266b/games/death-stranding-2/include/ds2sbs/two_views.hpp) | GPL-3.0-only | `src/decima/stereo.h`, `docs/hooks/1.10.89.0.md` |
| Original and replacement byte ranges for 40 stereo adjustments, and the 44 site RVAs normalized to signature starts | [flat-to-3d, two_views.hpp](https://github.com/iannitram/flat-to-3d/blob/bf5dce6cb7c2d0aa141137d8249dc5cdb855266b/games/death-stranding-2/include/ds2sbs/two_views.hpp#L42-L145) and [DS2 hook map](https://github.com/iannitram/flat-to-3d/blob/bf5dce6cb7c2d0aa141137d8249dc5cdb855266b/docs/hooks/3280350-death-stranding-2.md#L122-L169) by iannitram | GPL-3.0-only | `src/decima/stereo_sites.h`, `docs/hooks/1.10.89.0.md` |
| Consumer calling convention and input layouts for the camera observer | [flat-to-3d, decima_types.hpp and two_views.hpp](https://github.com/iannitram/flat-to-3d/tree/bf5dce6cb7c2d0aa141137d8249dc5cdb855266b/games/death-stranding-2/include/ds2sbs) | GPL-3.0-only | `src/decima/view_source.*` |
| Local eye-record layout, builder calling conventions, viewport split, horizontal frustum fitting and first-frame history | [flat-to-3d, two_views.hpp](https://github.com/iannitram/flat-to-3d/blob/bf5dce6cb7c2d0aa141137d8249dc5cdb855266b/games/death-stranding-2/include/ds2sbs/two_views.hpp#L153-L225) and [two_views.cpp](https://github.com/iannitram/flat-to-3d/blob/bf5dce6cb7c2d0aa141137d8249dc5cdb855266b/games/death-stranding-2/src/two_views.cpp#L117-L177) by iannitram | GPL-3.0-only | `src/decima/eye_records.*`, `docs/hooks/1.10.89.0.md` |
| The interface pass, its signature and the idea of giving it the game's empty texture | [flat-to-3d, two_views.cpp](https://github.com/iannitram/flat-to-3d/blob/4bcd3c8/games/death-stranding-2/src/two_views.cpp#L330-L372) | GPL-3.0-only | `src/decima/tile_view.*`, `src/ds2/eye_tiles.cpp` |
| Two traps of a `version.dll` proxy: no library loading from `DllMain`, and acting only in the game's process. Ideas only; no code copied | [flat-to-3d](https://github.com/iannitram/flat-to-3d), `games/death-stranding-2` | GPL-3.0 | `src/loader/` |
| Two `StreamingManager` signatures and their meaning | [flat-to-3d](https://github.com/iannitram/flat-to-3d), `docs/hooks/3280350-death-stranding-2.md`, which credits [ds2-arachnophobia-mod](https://github.com/ahvonenj/ds2-arachnophobia-mod) by ahvonenj | GPL-3.0 | `docs/hooks/1.10.89.0.md` |
| Type names, sizes, bases, attribute offsets and message lists of this build, used only to check what the executable says; nothing copied. [odradek](https://github.com/ShadelessFox/odradek) `odradek-game-ds2/src/main/resources/types.json` at `54d0fe2f` | ShadelessFox | GPL-3.0 | Engine type research (comparison only) |
| Field order of the engine's runtime type records, read from `crates/libdecima_rtti/src/sys/mod.rs` of [cauldron](https://github.com/cauldronloader/cauldron) at `2cc6678c`; every offset re-derived from this executable; no code copied | cauldronloader | GPL-3.0 | Engine type research (comparison only) |
| The passes that make the pictures between two real pairs, and the choice of the moment that each refresh shows, adapted to two eyes in one picture and to this game's depth and motion | [FS25VR, src/warp.cpp and src/warp.h](https://github.com/206airmail/FS25VR) at `d7fa2a17`, copyright 2026 nick10180 | MIT, kept in `frame_warp.hlsl` | `src/render/frame_warp.*`, `src/render/warp_views.hlsl`, `src/render/warp_motion.hlsl`, `src/core/made_frame.h` |

## From TOCS VR

`tocs-vr` is the maintainer's earlier mod, a private repository. He owns this code and puts these files under this project's licence. Copied once from commit `e872142ba`, without the `OpenXr` prefix and with 64-bit handles in the tests; the two projects are not kept in sync.

| Here | There |
|---|---|
| `src/xr/frame_cycle.*` | `src/vr_core/runtime/openxr_frame_cycle_policy.*` |
| `src/xr/session_state.*` | `src/vr_core/runtime/openxr_session_state_policy.*` |
| `src/xr/projection_layer.*` | `src/vr_core/runtime/openxr_projection_layer.*` |
| `src/xr/view_capability.*` | `src/vr_core/runtime/openxr_view_capability.*` |
| `src/xr/session_plan.*`, without the evidence of a destroyed session | `src/vr_core/runtime/openxr_session_plan.*` and `openxr_session_capability.h` |
| `src/xr/frame_submission.*`, without depth layers | `src/vr_core/runtime/openxr_frame_submission.*` |
| `src/xr/touch_profile.*`, as lists of bindings, one action per input for both hands, without the dominant hand's swap and the rebinding | `src/input/openxr_touch_action_profile.*` (`03177a58c`) |
| `src/xr/action_lifecycle.*` and `src/xr/input_api.h`, one table of calls for all the controller code, without the optional action slots | `src/input/openxr_action_profile_lifecycle.*` (`d39ada125`) |
| `src/xr/action_sync.*`, one read per hand | `src/input/openxr_action_session_sync.*` (`53792db83`) |
| `src/xr/hand_spaces.*`, the creation of the spaces | `src/input/openxr_hand_action_spaces.*` (`c4c8cc7cb`) |
| `src/xr/hand_spaces.*`, the locating, each pose judged on its own, not all four or none | `src/input/openxr_hand_pose_probe.*` (`3c07a7d56`) |
| `src/xr/touch_input.*`, without the counters and the interaction profile query | `src/input/openxr_touch_input_monitor.*` (`f4057200b`) |
| `src/xr/haptics.*`, without the test pulse | `src/input/openxr_haptic_feedback.*` (`46bd6b38f`) |
| `src/core/arm_ik.*`, as rigid moves in `core` types, without the palette matrices and the character's joints | `src/body/own_arm_ik.*` (`70012a192`) |
| `src/core/hand_smoothing.*`, the One Euro filter only | `src/body/hand_pose_smoothing.h` (`9b98683f1`) |
| `src/core/snap_turn.h`, with `allowed` in place of the game's contexts | `src/camera/snap_turn_policy.h` (`a8697cbd9`) |
| `tests/unit/` `touch_profile`, `action_lifecycle`, `action_sync`, `hand_spaces`, `touch_input`, `arm_ik`, `hand_smoothing` and `snap_turn` tests: the cases kept, rewritten for the new code, with one fake OpenXR in `fake_input.h` | `tests/native/openxr_*_tests.cpp`, `own_arm_ik_tests.cpp`, `vr_presence_tests.cpp` (smoothing), `snap_turn_policy_tests.cpp` (policy) |
| `tests/unit/` tests of the same names | `tests/native/openxr_*_tests.cpp` |

## What may come in

- **GPL-3.0-compatible licences** (GPL-3, MIT, BSD, Apache-2.0): yes, with credit here.
- **No licence, or all rights reserved** (UEVR outside its MIT folders, BRIDGER): read only, do not copy.
- **R.E.A.L. VR**: nothing from it, including addresses other projects took from it.
- **NVIDIA DLSS**: never bundle the DLLs or the SDK. The game ships its own.
- **Game content**: never, in any form.
