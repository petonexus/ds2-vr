# From a player report to a tested change

[Português do Brasil](DEVELOPMENT.pt-BR.md) · [Repository instructions](../AGENTS.md) · [Build on Windows](BUILD.md) · [Contributing](../CONTRIBUTING.md)

Start in the [source repository](https://github.com/petonexus/ds2-vr). A first contribution can be as small as a test using a few numbers. The [distribution repository](https://github.com/petonexus/ds2-vr-releases) contains Player documentation and releases.

## First ten minutes

1. Read [the issue templates](../.github/ISSUE_TEMPLATE) and pick one behavior. State how to recognize success and what to keep unchanged.
2. Check `git status --short --branch` and inspect local changes. For a contribution, use a branch in your fork. Work from the repository root.
3. Try these commands with CMake 3.20+ and a C++20 compiler. They need no game, headset, account or extra libraries.

```sh
cmake -S cmake/core-only -B out/core -DCMAKE_BUILD_TYPE=Release -DBUILD_TESTING=ON
cmake --build out/core --config Release
ctest --test-dir out/core -C Release --output-on-failure --no-tests=error
```

Expect eight tests. If one fails, save the first failure, compiler version and configuration. For a first exercise, read `TestOnlyWhenAllowed` in [snap_turn_tests.cpp](../tests/unit/core/snap_turn_tests.cpp). It checks what happens when turning becomes available while a stick is held. Try the opposite direction and verify that releasing and pushing again yields a single turn.

## Pick a route

| Change | Start here | First check |
| --- | --- | --- |
| Turning, hands or eye projection | [Core](../src/core) and [tests](../tests/unit/core) | Choose a [portable test](../cmake/core-only/CMakeLists.txt) if it covers the behavior. |
| Controller input or VR help | [Ear gesture](../src/core/ear_pad.h), [control table](LIVE.md) and [panel copy](../src/ds2/panel_copy.cpp) | On Windows run `python tools/vrdev.py test '^ear_pad$'`. |
| Player, Dev or setup advice | [Player](../tools/player) and [Dev](../tools/launcher) | Use the [launcher test commands](../.agents/skills/ds2-vr-player/SKILL.md#choose-checks-from-the-root). |
| Rendering, integration or startup | [Architecture](ARCHITECTURE.md) and [source map](BUILD.md#source-map) | On Windows select a matching suite with `python tools/vrdev.py test --list`. |
| Hardware compatibility | [Compatibility report](../.github/ISSUE_TEMPLATE/compatibility.md) | State the exact hardware, build, settings and what was observed in the headset. |

The complete Windows build has [additional prerequisites](BUILD.md#test-prerequisites). A new contributor can leave the game path unset and use an external lab. The first full build can download dependencies. Keep local settings, game data and evidence private.

For a quick check of frame counting and screen placement, run `ctest --test-dir out/core -C Release -R "^(fps_meter|screen)$" --no-tests=error --output-on-failure` after the standalone build. The [meter tests](../tests/unit/core/fps_meter_tests.cpp) use simulated time. The [screen tests](../tests/unit/core/screen_tests.cpp) project the corners into both eyes. Check drawing and text detection separately on Windows.

## Worked example

A report says “The stick does nothing and all I can see is the D-pad.” Split the observation into two questions.

**Does input reach a visible menu?** Have the tester center the stick, keep the same hand beside that ear and move the stick again. Either side works in menus, without Grip. For a code change, inspect the [ear gesture tests](../tests/unit/core/ear_pad_tests.cpp). Check an input already held on entry, the release, the next direction and what happens on exit. Use synthetic poses. Preserve ordinary movement away from the ear.

**Are the choice labels visible?** Record the build, scene mode, viewing direction and affected eye. In the scene test build, check whether the whole picture appears automatically or when a hand stays beside the ear with the stick centered. Do not confirm an unreadable choice. This behavior needs a check in the affected scene on a headset.

For the synthetic case, run `python tools/vrdev.py test '^(scene_show|screen|hud_scan|region_ring|live_vr_return_choice_(window|around))$'`. [Detection](../src/render/hud_scan.cpp) feeds the [decision to show a whole picture](../src/ds2/scene_show.cpp). The [simulator test](../tests/live/vr_return_test.cpp) checks four colored labels in both eyes, a steady screen after a glance, a neutral controller and a return to the chosen view. The VR status field `scene_read` distinguishes `none`, `edge`, `labels` and `ear`. `scene_read_shown` reports the reason for the last fully lit reading screen, or `none` once the next view is submitted. `scene_read_frames` counts its accepted frames since VR started. The tester must still confirm legibility in the headset.

For an input bug, add a focused case, observe the failure, edit the smallest responsible layer and rerun the same command. Then check the adjacent interaction. For a copy change, verify English and Brazilian Portuguese in both a small window and the normal layout. Check keyboard navigation and language persistence.

## Checking FPS inside VR

Enable **Show FPS in VR** under Picture in Player or Settings → Frame stats in VR. Watch the same short route in each mode. Report the three values together with Hz, headset, build and mode. Keep any OFXR F6 result separate. [Controls](LIVE.md) explains which submissions count.

Run `python tools/vrdev.py test '^(fps_meter|fps_card|fps_overlay|vr_photo|live_vr_return_fps_(plain|native|external))$'`. The [meter](../src/core/fps_meter.cpp) uses elapsed time. The [overlay](../src/ds2/fps_overlay.cpp) reuses the photo slot. The [simulator](../tests/live/vr_return_test.cpp) checks position in both eyes, generation modes, language changes and menu transitions. Simulator FPS depends on the fixture clock and host load. Measure performance on a real headset.

## Before a pull request

1. Run [checks that cover the change](BUILD.md#choosing-a-check). On Windows, `check unit` is partial, `check` can reuse passing cases and `check all` reruns everything in the configured test environment. A clean full run may still skip a game-build comparison when the game is absent.
2. Inspect `git diff`, `git diff --cached` and `git status --short`. Check whitespace with `git diff --check` and `git diff --cached --check`. Remove accidental files from the proposed change. Keep unrelated work intact.
3. Fill in the [pull request template](../.github/pull_request_template.md) in English. Include a minimal example, commands, fresh and reused results, skipped checks and the next hardware test. Omit private evidence and spoilers.
4. The [portable workflow](../.github/workflows/portable-core.yml) exercises eight suites on Linux and Windows for pull requests to main. A maintainer reviews the broader Windows and hardware evidence separately. [Packaging and publication](https://github.com/petonexus/ds2-vr-releases/blob/main/RELEASING.md) are separate release steps.

## Optional skills

Read [AGENTS.md](../AGENTS.md) first. Each skill is a Markdown guide under [`.agents/skills/`](../.agents/skills) with optional interface metadata. Open the checkout in a tool that supports repository skills and select a skill by name, or open its `SKILL.md` and follow the steps directly. No global installation, private service or maintainer account is needed to read these guides.

| Skill | Example request |
| --- | --- |
| [`$ds2-vr-issue`](../.agents/skills/ds2-vr-issue/SKILL.md) | Turn this anonymized report into a draft issue and one test. Keep the draft local. |
| [`$ds2-vr-check`](../.agents/skills/ds2-vr-check/SKILL.md) | Check this snap-turn change with the portable suite and tell me which paths remain untested. |
| [`$ds2-vr-player`](../.agents/skills/ds2-vr-player/SKILL.md) | Review the new menu hint in English and Portuguese with the test launchers. |
| [`$ds2-vr-bench`](../.agents/skills/ds2-vr-bench/SKILL.md) | Read the local lab and explain whether two trials are comparable. Leave the game closed. |

A useful handoff names the behavior, the revision, the first reproducer, the result after the change and one open question. Keep raw reports and recordings private. See [saves](SAVES.md) and [security](../SECURITY.md).
