# Death Stranding 2 VR

An unofficial, free VR mod in development for the PC version of *Death Stranding 2: On the Beach*. The goal is to take a delivery from pickup to drop-off in first person, using your hands to handle cargo.

**For contributors.** This repository builds a C++ library and six test programs. There is no playable download here. The game integration, headset runtime and installer are outside this build.

## What you can work on

| Area | Code | Test suite |
| --- | --- | --- |
| Head position and eye separation | [Eye poses](src/core/eyes.h) and [pose math](src/core/pose.h) | `core` |
| Field of view and depth for each eye | [Projection](src/core/projection.h) | `projection` |
| Aligning tracking space with the player | [Head anchor](src/core/head_anchor.h) | `head_anchor` |
| Turning once per stick push | [Snap turning](src/core/snap_turn.h) | `snap_turn` |
| Reducing hand tremor while following quick movements | [Hand smoothing](src/core/hand_smoothing.h) | `hand_smoothing` |
| Picking up, holding and releasing cargo | [Hand contact](src/core/hand_grab.h) | `hand_grab` |

## Build and test

Use CMake 3.20 or newer and a C++20 compiler. On Windows, install Visual Studio Build Tools with **Desktop development with C++** and the CMake tools. Open a Developer PowerShell in the project root.

```sh
cmake -S . -B build
cmake --build build --config Release
ctest --test-dir build -C Release --output-on-failure --no-tests=error
```

For a single-configuration generator such as Ninja, add `-DCMAKE_BUILD_TYPE=Release` to the first command.

The tests use synthetic inputs and run offline. You can run all six without the game, a headset or an OpenXR installation.

## Join in

Start with [one test](tests/unit/core/snap_turn_tests.cpp). Hold the stick through a menu transition and check that turning stays disabled until the player releases it. The [contribution guide](CONTRIBUTING.md) explains how to run that suite, report a problem and submit a change.

## Authorship and license

Marco (petonexus) maintains this project. The hand smoothing filter, snap turning logic and related tests build on Marco's earlier work for Trails VR.

The source and tests are licensed under [GPL-3.0-or-later](LICENSE). This independent fan project has no affiliation with Kojima Productions, Sony Interactive Entertainment or Nixxes. All trademarks belong to their respective owners.
