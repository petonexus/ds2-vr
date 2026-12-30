# From a player report to a tested change

[Documentation](README.md) · [Português do Brasil](DEVELOPMENT.pt-BR.md) · [Repository instructions](../AGENTS.md) · [Build on Windows](BUILD.md) · [Contributing](../CONTRIBUTING.md)

Start with a [small C++ test](#first-ten-minutes), [improve the docs](#documentation-changes) or [share a headset result](https://github.com/petonexus/ds2-vr/issues/new?template=compatibility.md). For downloads and installation, see the [Player guide](https://github.com/petonexus/ds2-vr-releases).

## First ten minutes

1. Work from the root of the [source repository](https://github.com/petonexus/ds2-vr). Check `git status --short --branch` for existing changes. To contribute, use a branch in your fork.
2. Run the [standalone build and tests](../README.md#build-and-test) with CMake 3.20+ and a C++20 compiler. Expect eight passing suites. If one fails, note the first failure, compiler version and build configuration before editing.
3. Open `TestOnlyWhenAllowed` in [snap_turn_tests.cpp](../tests/unit/core/snap_turn_tests.cpp). It already covers holding the stick **right** while a menu closes. Add the **left** case alongside it using a fresh state and the [default settings](../src/core/snap_turn.h).

Call `UpdateSnapTurn(state, config, stick_x, allowed)` once per row, keeping the same state. Use `Require` to check the returned `applied_degrees`.

| Action | `stick_x` | `allowed` | Expected `applied_degrees` |
| --- | --- | --- | --- |
| Hold left in the menu | `-1.0f` | `false` | `0` |
| Close the menu while holding left | `-1.0f` | `true` | `0` |
| Release | `0.0f` | `true` | `0` |
| Push left again | `-1.0f` | `true` | `-45` |
| Keep holding | `-1.0f` | `true` | `0` |

Rebuild and run just that suite. CMake builds the target `snap_turn_tests` and CTest runs it as `snap_turn`.

```sh
cmake --build out/core --config Release --target snap_turn_tests
ctest --test-dir out/core -C Release -R "^snap_turn$" --output-on-failure --no-tests=error
```

Expect one passing suite. With the Visual Studio generator, a warning that CMake ignored `CMAKE_BUILD_TYPE` is normal. The build uses `--config Release`.

This exercise checks existing behavior. For a bug fix, first show the failure with synthetic input, then rerun the same case after the fix.

## Documentation changes

For a guide, follow the steps as a new reader would. Preview the Markdown, open changed links and compare the translated versions. Then use the [PR checklist](#before-a-pull-request). For these files, also check the output they feed.

- [Player guides](player/README.txt) ship in the ZIP. Keep the [Portuguese text](player/LEIA-ME.txt) in sync, preserve the placeholders and run `python -m unittest tools.tests.test_player_package` from the repository root. This uses test files.
- [Control instructions](LIVE.md#editing-the-guide) appear in the mod. Check the table and its translations as described below.

## Pick a route

| Change | Start here | First check |
| --- | --- | --- |
| Turning, tracking or projection | [Core](../src/core) and [unit tests](../tests/unit/core) | The [standalone build](../cmake/core-only/CMakeLists.txt) covers `core`, `projection`, `head_anchor`, `snap_turn`, `hand_smoothing` and `hand_grab`. |
| FPS and scene framing | [Frame counter](../tests/unit/core/fps_meter_tests.cpp) and [screen placement](../tests/unit/core/screen_tests.cpp) | `fps_meter` uses a simulated clock. `screen` projects the corners into both eyes. Both suites are portable. |
| Menu directions | [Ear gesture](../src/core/ear_pad.h) and [tests](../tests/unit/core/ear_pad_tests.cpp) | On Windows run `python tools/vrdev.py test '^ear_pad$'`. |
| VR control guide | [English table](LIVE.md) and [Portuguese text](../src/ds2/panel_copy.cpp) | CMake reads the table. Preserve its markers and columns. On Windows run `python tools/vrdev.py test '^controls$'`. |
| Player, Dev or setup advice | [Player](../tools/player) and [Dev](../tools/launcher) | Follow the [launcher checklist](../.agents/skills/ds2-vr-player/SKILL.md#choose-checks-from-the-root). Check both languages, keyboard focus and text fit in a narrow window. |
| Rendering, integration or startup | [Architecture](ARCHITECTURE.md) and [source map](BUILD.md#source-map) | On Windows, `python tools/vrdev.py test --list` lists available tests. Pick a name and substitute it for `ear_pad` above. |

After the standalone build, run the two FPS and framing suites together. Drawing and label detection need separate Windows checks.

```sh
ctest --test-dir out/core -C Release -R "^(fps_meter|screen)$" --no-tests=error --output-on-failure
```

Before using `vrdev.py`, follow the [Windows setup](BUILD.md#full-development-build). Set `lab_dir` in a private `local.toml` to a writable directory outside the checkout. The repository's `lab/` contains source code. You can omit `game_dir`. Even `test --list` configures the project and may download dependencies.

## Worked example

A report says “The stick does nothing and all I can see is the D-pad.” Split the observation into two questions.

**Are the choices legible?** If only the icon is visible, avoid confirming a choice. Record the build, scene mode, affected eye, viewing direction and whether facing forward changes the crop. In a real-time scene on Alpha 2, check whether the full picture appears automatically. If needed, face forward and hold either hand beside the ear on the same side, with the stick centered and Grip released. Wait until you can read the choices before moving the stick. Verify legibility in both eyes and check that the previous view returns after the choices disappear.

**Does a readable menu respond?** Let the left stick center, hold the left hand beside the left ear and push the stick again. In menus the right hand and stick work the same way by the right ear. Leave Grip released.

In the [ear gesture tests](../tests/unit/core/ear_pad_tests.cpp), `Entering` checks that raising a hand with the stick already tilted sends no direction until the stick returns to center and moves again. `Leaving` checks that lowering the hand with the stick tilted causes no unintended walking or turning. Both tests use synthetic poses and cover input only.

On Windows, check the [label detection](../src/render/hud_scan.cpp), [scene logic](../src/ds2/scene_show.cpp) and [simulator cases](../tests/live/vr_return_test.cpp) together.

```powershell
python tools/vrdev.py test '^(scene_show|screen|hud_scan|region_ring|live_vr_return_choice_(window|around))$'
```

The simulator checks four colored markers in each eye, a steady screen as the head turns, neutral input before selection and a return to the chosen view. Reading actual text still needs a headset. To distinguish a request from a displayed frame, check the [VR status fields](../src/ds2/vr_report.cpp).

| Field | Meaning |
| --- | --- |
| `scene_read` | Current request to show the full picture. Possible values are `none`, `edge`, `labels` and `ear`. |
| `scene_read_shown` | Reason for the last fully lit reading screen. Returns to `none` when the next view is submitted. |
| `scene_read_frames` | Total accepted reading frames since the VR session started. |

## Checking FPS inside VR

In Player, choose **Picture → Show FPS in VR**. In the headset, use **Settings → Frame stats → Show FPS in VR**. Close the panel and wait one second in first person. Repeat the same short route in each mode. Report **Original**, **Generated** and **Submitted** together with the refresh rate, headset, build and mode. The [Player guide](player/README.txt) explains the counts. With OFXR, **Generated** shows `--`. Report the F6 reading separately.

Run the Windows checks for the [meter](../src/core/fps_meter.cpp), [overlay](../src/ds2/fps_overlay.cpp) and wrist photos. The overlay reuses the photo slot.

```powershell
python tools/vrdev.py test '^(fps_meter|fps_card|fps_overlay|vr_photo|live_vr_return_fps_(plain|native|external))$'
```

The [simulator](../tests/live/vr_return_test.cpp) checks placement in both eyes, frame generation modes, language changes and menu transitions. Its FPS depends on the simulated clock and host load. Measure performance in the headset.

## Before a pull request

1. For the exercise, rebuild and rerun [all eight suites](../README.md#build-and-test). For other changes, choose [checks that cover the behavior](BUILD.md#choosing-a-check). The [pull request workflow](../.github/workflows/portable-core.yml) runs the portable suites on Linux and Windows for `main`.
2. Review `git status --short`, `git diff` and `git diff --cached`. Run `git diff --check` and `git diff --cached --check`. Commit only the intended files and push your branch to your fork.
3. Open a pull request against `petonexus/ds2-vr:main`. Complete the [template](../.github/pull_request_template.md) in English. Give a small before-and-after example. For code changes, include commands, compiler and configuration. Separate fresh, cached, failed and skipped checks. Say what still needs a simulator or headset.

For a new feature or a change players can see or feel, [show it in action](../CONTRIBUTING.md#show-the-feature-in-action). Link a short video on YouTube or another host, or include a reproducible test with the expected and observed results.

Keep [saves](SAVES.md), logs, raw recordings and personal data private. Leave out spoilers. See [security reporting](../SECURITY.md) for sensitive issues.

## Optional skills

Read [AGENTS.md](../AGENTS.md) first. Select a skill by name in a compatible tool or follow its `SKILL.md` as a checklist. No global installation is needed.

| Skill | Example request |
| --- | --- |
| [`$ds2-vr-issue`](../.agents/skills/ds2-vr-issue/SKILL.md) | Draft a bug report from these anonymized steps and propose one regression test. Keep the draft local. |
| [`$ds2-vr-check`](../.agents/skills/ds2-vr-check/SKILL.md) | Run the portable suites for this snap-turn change and tell me what remains untested. |
| [`$ds2-vr-test`](../.agents/skills/ds2-vr-test/SKILL.md) | Plan a [playtest](TESTING.md) for a turn after closing a menu. Run the offline checks and give me one short headset exercise. |
| [`$ds2-vr-player`](../.agents/skills/ds2-vr-player/SKILL.md) | Check the new menu hint in English and Brazilian Portuguese using the launcher tests. |
| [`$ds2-vr-bench`](../.agents/skills/ds2-vr-bench/SKILL.md) | Compare these two existing trials in my external lab. Keep the game closed. |
