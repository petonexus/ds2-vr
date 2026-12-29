# Death Stranding 2 VR

[Português do Brasil](README.pt-BR.md) · [Player releases](https://github.com/petonexus/ds2-vr-releases/releases) · [Controls](docs/LIVE.md) · [Contributing](CONTRIBUTING.md)

A free, unofficial VR mod for the Steam edition of *Death Stranding 2: On the Beach* on Windows. Walk in first person, handle cargo with tracked controllers, use your wrist display and steer vehicles with your hands.

**R47 · Alpha 2** adds an optional in-headset FPS counter and a full view of scene choices when labels are cut off. This repository contains the Windows mod, both launchers, tests and build tools. [Player releases](https://github.com/petonexus/ds2-vr-releases/releases) are kept separately.

> [!IMPORTANT]
> The mod uses your regular saves. Back them up before playing. Some scenes crop choice text and leave only the D-pad icon, even in Window mode. Avoid confirming choices you cannot read.

## Choose your starting point

| I want to… | Start here |
| --- | --- |
| Play in VR | Check [Player releases](https://github.com/petonexus/ds2-vr-releases/releases) for a packaged build. |
| Report a problem or propose a feature | [Search existing issues](https://github.com/petonexus/ds2-vr/issues) and read [how to report a problem](CONTRIBUTING.md#report-a-problem). |
| Test tracking, controls, FPS or screen placement without a headset | Run the [eight standalone suites](#build-and-test). |
| Build the mod, Player or developer launcher | Follow the [Windows development guide](docs/BUILD.md). |
| Make a first contribution or work with a coding agent | Follow the [development workflow](docs/DEVELOPMENT.md), read [AGENTS.md](AGENTS.md) or try the [four optional skills](docs/DEVELOPMENT.md#optional-skills). |

## Playing

1. Check the [Player guide](https://github.com/petonexus/ds2-vr-releases#install-and-play) and [release notes](https://github.com/petonexus/ds2-vr-releases/releases). Use the named Player ZIP under **Assets** when available. It contains `DS2 VR Player.exe` and the matching guides. GitHub’s automatic source archives are for developers.
2. Close the game, check your Steam account, wait for sync and [back up your saves](docs/SAVES.md). Verify the SHA-256 in the release notes. Extract the ZIP outside the game folder and follow `README.txt` to install or remove the mod. If the new Player shows **Previous version**, check the build and folder, then select **Remove** and confirm. Select **Install** to update. An unrecognized `version.dll` stays in place.
3. Connect your OpenXR headset and controllers. Start with **Balanced** on GeForce, **Light** for a lower output limit and external frame generation off. Recenter in VR under **Settings → Recenter**. Stop if you feel uncomfortable.

The Player, developer launcher and VR panel use Brazilian Portuguese on Portuguese Windows installations and English everywhere else. A saved choice takes priority. You can change it at the top of the launcher or under **Settings → Comfort → Language** in VR.

### What has been tested

An earlier R47 build (`aa9eb66`) covered roughly the first hour in a headset, including a delivery, combat, the map and a manual save. See the release notes for checks on the exact build you download. The full campaign remains untested.

| Area | Reference session |
| --- | --- |
| Game | Steam `1.10.89.0` on Windows 11, Direct3D 12 |
| PC | Core i5-13400F, 64 GB RAM, RTX 4080 SUPER 16 GB |
| VR | Quest 3 at 90 Hz, Virtual Desktop OpenXR (VDXR), Touch controllers |
| Picture | Native Framegen, mostly Balanced, up to 1792 × 2016 per eye |

**No minimum GPU or VRAM has been established.** The RTX 5070 and other configurations still need testing. Radeon support uses AMD FSR and is experimental. Intel graphics are unsupported.

### Controls and known issues

- **To see FPS while playing**, enable **Picture → Show FPS in VR** in Player or **Settings → Frame stats → Show FPS in VR** in the headset. The counter starts off. Close the panel and wait about a second. Look in the upper right for original pairs, new native frames and submissions to OpenXR. [Read the counter](docs/player/README.txt) before comparing runs. The original Alpha 1 package predates this option.
- For stick climbing, switch off **Ropes and ladders by hand** under **Settings → Comfort** in this build. **Two hands on ledges** applies to pulling yourself over an edge.
- On foot, tap Menu on the left controller to open the VR panel. Hold Menu to open the game menu. In a game menu, hold Menu for one second to open the VR panel.
- **Menu ignoring the stick?** Center the left stick, hold your left hand beside your left ear and move that stick again to send D-pad directions. No Grip needed. The right hand and right stick work the same way in menus.
- **Only the D-pad icon is visible?** In this experimental build, the mod can show a flat picture of the whole scene when it detects clipped labels. To request it yourself in a real-time scene, face forward and hold either hand beside the ear on that side with the stick centered. No Grip needed. Wait until you can read the choices before moving that stick. Center it again and lower your hand. The previous view should return a few seconds after the labels disappear. This feature needs headset testing and is absent from the original Alpha 1 package.
- Scene edges may clip at some angles. Water can look darker in one eye. **Performance** uses experimental One Eye rendering and may show artifacts in motion.

See the [control table](docs/LIVE.md) and [known issues](https://github.com/petonexus/ds2-vr-releases#known-issues). For a [test report](CONTRIBUTING.md#report-a-problem), include the mod and game builds, GPU, headset, runtime, actual Hz and picture settings. Keep saves, captures and support ZIPs private.

## What you can work on

| Area | Source | Focused example |
| --- | --- | --- |
| Eye poses and separation | [Eyes](src/core/eyes.h) and [pose math](src/core/pose.h) | `core` |
| Field of view and depth | [Projection](src/core/projection.h) | `projection` |
| Tracking space and the player | [Head anchor](src/core/head_anchor.h) | `head_anchor` |
| Turning once per stick push | [Snap turning](src/core/snap_turn.h) | `snap_turn` |
| Hand tremor and quick movements | [Hand smoothing](src/core/hand_smoothing.h) | `hand_smoothing` |
| Picking up and releasing cargo | [Hand contact](src/core/hand_grab.h) | `hand_grab` |

For the full mod, see the [source layers](src/README.md), [desktop Player](tools/player), [developer launcher](tools/launcher) and [test guide](docs/BUILD.md#choosing-a-check).

## Build and test

The standalone core uses CMake 3.20 or newer and a C++20 compiler. These eight suites use synthetic input and run offline without the game, a headset or OpenXR. Run these commands from the repository root. The [portable core workflow](.github/workflows/portable-core.yml) also runs the suites on Windows and Linux for pull requests to main. On Windows, use Developer PowerShell with **Desktop development with C++** installed.

```sh
cmake -S cmake/core-only -B out/core -DCMAKE_BUILD_TYPE=Release
cmake --build out/core --config Release
ctest --test-dir out/core -C Release --output-on-failure --no-tests=error
```

The [FPS tests](tests/unit/core/fps_meter_tests.cpp) check frame counts and where the counter sits. The [screen tests](tests/unit/core/screen_tests.cpp) check that choices fit both eyes. For a first contribution, try [this stick-turn test](tests/unit/core/snap_turn_tests.cpp). Hold the stick through a menu transition and check when turning becomes available again.

## Authorship and license

Marco ([petonexus](https://github.com/petonexus)) maintains the project. The hand smoothing filter, snap turning logic and related tests build on Marco's earlier work for Trails VR.

The project's default license is [GPL-3.0-or-later](LICENSE). Some files carry their own notices, including `GPL-3.0-only`. See the file headers and [third-party notices](THIRD_PARTY.md) for sources and attribution.

Read the [game license agreement](https://store.steampowered.com/eula/3280350_eula_0) before using or developing the mod. This independent fan project has no affiliation with Kojima Productions, Sony Interactive Entertainment or Nixxes. All trademarks belong to their respective owners.
