---
name: ds2-vr-check
description: Use when selecting, running or diagnosing checks for a DS2 VR code change, from portable core tests to the full Windows simulator suite.
---

# Check a DS2 VR change

Start at the repo root. Read [AGENTS.md](../../../AGENTS.md) and inspect `git status --short --branch`, the working diff and the staged diff. For a review, compare the branch with its intended base. Include new files. Identify the one behavior most likely to regress and a neighboring behavior to protect.

## Match the test to the change

- For eye projection, head anchoring, hand tracking or snap turn, use `core`, `projection`, `head_anchor`, `snap_turn`, `hand_smoothing` or `hand_grab` below.
- For FPS timing and placement, use `fps_meter`. For the temporary choice screen, use `screen`. Both run on the portable path. The full Windows checks cover drawing, detection and OpenXR submissions.
- For other native code, use the [Windows setup](../../../docs/BUILD.md), then `python tools/vrdev.py test --list`. Match a name exactly. For example, run `python tools/vrdev.py test '^fit$'` and `python tools/vrdev.py test '^fit$' asan`.
- For launcher changes, follow the [launcher checks](../ds2-vr-player/SKILL.md). For Python, select the matching `test_*.py` modules under `tools/tests`.

### Portable path

Use CMake 3.20+ and C++20. These commands use only the checkout and local toolchain. Replace `snap_turn` with the relevant case.

```sh
cmake -S cmake/core-only -B out/core -DCMAKE_BUILD_TYPE=Release -DBUILD_TESTING=ON
cmake --build out/core --config Release --target snap_turn_tests
ctest --test-dir out/core -C Release -R "^snap_turn$" --no-tests=error --output-on-failure
cmake --build out/core --config Release
ctest --test-dir out/core -C Release --no-tests=error --output-on-failure
```

## Interpret the result

1. For a bug, demonstrate a failure with synthetic data when possible. Rerun the same command after the change. Keep assertions enabled and investigate a zero-test selection.
2. Expand coverage on a configured Windows machine. `python tools/vrdev.py check unit` runs a subset. `python tools/vrdev.py check` includes simulator cases and can reuse prior results. `python tools/vrdev.py check all` forces a fresh pass. The full build may fetch pinned dependencies. Keep the lab separate and never point a test at real saves.
3. For a failure record the first failing assertion, configuration, exit status and a command to reproduce it. Separate missing prerequisites from observed regressions. If results vary, use [bench](../ds2-vr-bench/SKILL.md) to inspect past runs.
4. Report the revision, diff scope, compiler, fresh and cached results, skips and remaining checks. Mention when only the portable cases ran. Avoid extrapolating simulator success to physical hardware.
