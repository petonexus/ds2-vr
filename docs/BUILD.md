# Windows development guide

[Documentation](README.md) · [First contribution](DEVELOPMENT.md) · [Choosing a check](#choosing-a-check) · [Player and Dev](#player-and-dev) · [Source map](#source-map)

For a change to projection, head tracking, snap turning or hand movement, start with the [standalone tests](../README.md#build-and-test). Their [CMake project](../cmake/core-only/CMakeLists.txt) uses CMake 3.20+ and C++20. It builds a subset of the core without the game, a headset or dependency downloads.

Use the Windows build below for the complete mod, launchers and simulator tests. You can build and test without installing the game. Read the [repository instructions](../AGENTS.md) before making a change.

## Full development build

Use a regular PowerShell window on Windows x64. The [build tools](../tools/machine.py) load the x64 compiler environment for you.

- Install Git and Python 3.12 or newer. Check that `python --version` reports the interpreter you intend to use.
- In Visual Studio or Build Tools, select **Desktop development with C++**. Include MSVC with C++23 support for [SafetyHook](../cmake/dependencies.cmake), the English language pack for header tracking and a Windows SDK with [`fxc.exe`](../cmake/shaders.cmake).
- Use CMake 3.28 or newer, CTest and Ninja. The tools look on `PATH` first, then in Visual Studio. An older CMake on `PATH` can take precedence.

Clone the source repository or your fork. Run the remaining commands from its root. To reproduce a specific release, use the source commit linked in the [release notes](https://github.com/petonexus/ds2-vr-releases/releases). GitHub’s automatic archives in the releases repository contain only distribution documentation.

```powershell
git clone https://github.com/petonexus/ds2-vr.git
Set-Location ds2-vr
```

Create a writable folder outside the checkout. In the repository root, create a private `local.toml` using [local.example.toml](../local.example.toml) as a guide. This is enough for a machine without the game. Replace the example path with your folder.

```toml
lab_dir = 'C:\VR-builds\lab'
```

Git ignores `local.toml`. A linked worktree uses its own copy first, then falls back to the main checkout’s file. With no `lab_dir`, builds use the checkout’s `build/` folder and the Dev launcher is unavailable. Keep the tracked [lab/](../lab) directory intact. It contains source code for scenes and trials.

Run [`doctor`](../tools/commands/doctor.py) and check the compiler, tools and lab lines. An unset game path is expected here. The first full configuration can fetch [OpenXR, SafetyHook, Dear ImGui and Barlow Condensed](../cmake/dependencies.cmake), even for `test --list`. Prepare `<lab_dir>/deps` before working offline.

```powershell
python tools/vrdev.py doctor
python tools/vrdev.py build
```

[`build`](../tools/commands/build.py) compiles the development module and its dependencies. Look for `dev/mod/ds2vr_mod.dll` under `<lab_dir>/build/<checkout>-<hash>/`. Each worktree gets its own directory. To make an installable Player ZIP, follow [Player and Dev](#player-and-dev).

## Reuse a worktree

For parallel Windows work, reserve a checkout with `place`. Each reservation gets a separate directory. Returning it keeps the branch, the Git history and both build presets. A later branch can use the same path, so CMake and Ninja can reuse unchanged outputs. The optional compiler cache still works across different directories.

Run the following from a checkout that has the command. Keeping the absolute path to the tool lets you return a worktree even from an older branch.

```powershell
$vrdev = (Resolve-Path .\tools\vrdev.py).Path
python $vrdev place
$path = python $vrdev place fix/example
if ($LASTEXITCODE -ne 0) { throw 'No worktree reserved' }
Push-Location -LiteralPath $path
```

An existing local branch keeps its tip. A new branch starts at the local `main` by default. To use another base, supply it explicitly, for example `python $vrdev place fix/example origin/main`. Keep private settings in the main checkout. Run the build or check for the new branch before using its binaries.

After committing your changes, finish any builds and game sessions using the checkout. Return it from its root, then leave the folder.

```powershell
python $vrdev place done
if ($LASTEXITCODE -ne 0) { throw 'The worktree was not returned' }
Pop-Location
```

There are up to twelve managed paths beside the main checkout, under `wt/<repository>-p01` through `-p12`. A reservation never expires by age. The tool checks Git state, local files, build locks and lab session markers again before switching. Resolve a refusal in the owning checkout. The command leaves manually created worktrees, existing lab folders and evidence in place. Build sizes can still vary. Using `git worktree add` directly still allocates a separate build.

## Test prerequisites

- **One native test.** The default [`dev` preset](../CMakePresets.json) works with the build tools above. For example, run `python tools/vrdev.py test '^snap_turn$'`.
- **Memory checks.** Install **C++ AddressSanitizer** in Visual Studio to use the `asan` preset. The commands `check unit`, `check` and `check all` build both presets.
- **Tool tests.** All three checks run [Python tests](../tools/tests). Install NumPy and Pillow in the same environment as `vrdev.py`, for example with `python -m pip install numpy Pillow`. The [test runner](../tools/tool_tests.py) ignores `PYTHONPATH`. Put Node.js on `PATH` to include the [launcher JavaScript tests](../tools/tests/test_launcher_page.py). They are skipped if Node.js is missing.
- **Simulator tests.** Run from a non-elevated terminal so OpenXR honors the simulator selection. The first run fetches [xr-sim](../tools/simulator.py) at a pinned commit and applies the [local patch](../tools/xr-sim.patch). To prepare the simulator for offline use, run [`python tools/vrdev.py sim`](../tools/commands/sim.py) while online. It builds and checks the runtime under `<lab_dir>/xr-sim`.

## Choosing a check

| Command or path | What it covers |
| --- | --- |
| [Standalone suites](../README.md#build-and-test) | Eight portable suites cover core behavior with synthetic inputs, including FPS and screen placement. No dependency fetch. |
| `python tools/vrdev.py test --list` | Configures the full Windows build and lists available cases. |
| `python tools/vrdev.py test '^snap_turn$' asan` | Runs [snap turning](../tests/unit/core/snap_turn_tests.cpp) with AddressSanitizer. Omit `asan` for `dev`. |
| `python tools/vrdev.py test '^loader_player_server$'` | Tests the [Player interface and local server](../tests/loader/player_server_test.py) with a stand-in for Steam. |
| `python tools/vrdev.py check unit` | Partial check. Excludes simulator, live and stand-in native tests. |
| `python tools/vrdev.py check` | Includes simulator tests. Reuses eligible results from previous passes. |
| `python tools/vrdev.py check all` | Reruns all tool modules once and the native tests under both presets, including simulator cases. |

The first column of `test --list` shows `unit` or `sim`. Pass a CTest regular expression matching **names** in the second column to [`test`](../tools/commands/test.py). Use anchors for an exact match and single quotes in PowerShell. This example checks controls, first steps and the Player together.

```powershell
python tools/vrdev.py test '^(controls|panel_first_steps|loader_player_server)$'
```

All [`check` variants](../tools/commands/check.py) enforce [project limits](../tools/limits.py) and compare the source with the [hook map](hooks/1.10.89.0.md). [Executable verification](../tools/signatures.py) looks for a matching game build in the configured lab and then in `game_dir`. If none matches [game.toml](../game.toml), that step is marked skipped. These checks leave the game closed.

In your [pull request](../.github/pull_request_template.md), distinguish fresh passes, reused results (`kept`), failures and skips. A unit test can verify a gesture’s output. A simulator can check both eye images. Comfort, perceived latency and control feel need a person wearing the headset.

## Optional motion replays

The default build uses synthetic input for motion tests. Some test files also contain replay cases, and the separate `recorded_punches` suite needs local samples. These observations stay outside the source tree. The public checks and Player build work without them.

If you maintain your own fixtures, set `replay_dir` in `local.toml` to an existing external directory with inputs organized by layer. **These files compile as C++ code.** Use only trusted inputs. [CMake](../cmake/replays.cmake) receives `DS2VR_REPLAY_DIR` for test targets only. Remove the setting to return to synthetic cases and report which set you used.

Run all suites compiled with motion samples in either preset. The command uses the CTest `replay` label assigned alongside the compile definition, so it follows changes to the suite list. The suites still run as unit tests in `check`. Without a configured sample folder, `--replays` stops before building.

```powershell
python tools/vrdev.py test --replays
python tools/vrdev.py test --replays asan
```

### Alpha checks

The optional [Controls, recovery and performance](../tools/launcher/rehearsals/alpha-continuity.json) rehearsal is available in Dev under **Session → Headset rehearsal**. Leave unobserved steps blank. Before a headset session, exercise the control transitions, recovery timers and save safeguards with synthetic inputs and a stand-in for the Player.

Use [Alpha 3 · PICO, balance and aim](../tools/launcher/rehearsals/alpha-field.json) to check one feature at a time. Start with the active scale and measured input, then check both eyes. Measure your arms in **Settings → Hands and body** in Dev or **Settings → Comfort** in the Player. Leave any step you did not observe unmarked.

Use [Alpha 3 · Map, cargo, room and rides](../tools/launcher/rehearsals/alpha-interactions.json) for hand releases, shoulder feedback, the room clock, ladder placement, zipline prompts and optional board steering. Repeat the return to centre after closing a list or panel with the stick held.

```powershell
python tools/vrdev.py test '^(body_map|body_screen|ear_pad|zipline_controls|head_timing|return_watch|loader_player_actions|fps_meter|fps_overlay|rehearsal_layout)$'
python -m unittest tools.tests.test_saves tools.tests.test_rehearsal_coverage tools.tests.test_bench_review tools.tests.test_bench_wrist tools.tests.test_launcher_rates
```

#### Wrist load

Use a saved Dev run to check the weight indicator after picking up or unloading cargo.

```powershell
python tools/vrdev.py bench wrist 20261218-100100 --samples
```

Each new cargo read counts once, even when the wrist panel submits it several times. The report compares the submitted state with the weight, warning threshold and capacity from that read, before rounding. A negative threshold disables the warning. Reaching capacity still counts as `over`. Older readings without a threshold or state count as `unclassified`. The optional `samples` list includes their measured weights.

Check `mismatches` for disagreements. In `changes`, `previous_t` and `t` are the two observation times in seconds from the first telemetry sample. A missing panel entry, invalid reading, missing state or disagreement breaks the comparison. The report starts a new sequence if the clock or submission count goes backwards. `lighter_returns` counts returns to normal accompanied by a lower measured weight. Changes between observations can go unseen. Confirm color, legibility and the actual unloading action in the headset.

#### Route performance

For each route, record the time at approach, during the slowdown and on exit. Keep the headset rate, resolution and rendering settings fixed. Compare a busy area, a road crossing and a lit area at night separately. For a baseline without VR, compare game frame times along the same route. A headset submission rate measures different work.

Use an existing Dev run ID and offsets in seconds from its first telemetry sample. Each interval includes its start and excludes its end, so adjacent intervals never count a sample twice. For example, to inspect seconds 20 through 39 of a run, including any memory readings and gaps, run

```powershell
python tools/vrdev.py bench performance 20261218-100100 --start 20 --end 40 --samples
```

Read `fps_original`, `fps_generated` and `fps_submitted` independently. The rates overlap. When available, `fps_pair_peak_ms` reports the longest predicted interval between first displays of new pairs over the last five readings. A peak near the start of a selected window can include earlier activity. A null summary means there were no valid readings for that counter in the interval. Check the sample count `n` before comparing medians. The [VR counter guide](LIVE.md#fps-in-vr) explains each reading.

Compare the active scale (`eye_percent`) with the measured input dimensions in Dev. Both DLSS and FSR report stereo dimensions in the original `dlss_input_*` and `dlss_output_*` fields. Use the game log to confirm the upscaler. The performance report separates a temporary PICO limit from an unrestricted session and from older logs with no evidence. For `pico_limit_percent`, zero clears the limit. A positive ceiling can exceed the active scale. A manual 60% choice alone does not identify the upscaler.

Run `python tools/pair_arrivals.py <run folder>` for the sequence of original pairs. A display jump requires an explicit link across unseen pairs. `worst_jumps` keeps up to 16 examples, ranked by the longest predicted display interval on the link or the next two uninterrupted pairs. `longest_present_ms` measures individual consecutive game Present calls through that peak, including intermediate pairs. The clocks describe different stages. A jump alone does not identify the cause.

To investigate a report of 8 FPS, check `pace[].display_windows`. An isolated 125 ms interval can coexist with many new pairs in the same second. Each complete window counts first displays of distinct pairs in the second after a recorded display, including the right endpoint. `fewest` gives the lowest count and `after_pair` locates its first occurrence. `two_seconds_at_most_8_each` counts starts followed by two consecutive full seconds with at most eight new pairs in each. Starts overlap, so the count cannot be read as a duration. These are predicted OpenXR display times. Gaps in the links, clock changes, recorded menus and panel visits break the measurement.

## Player and Dev

### Package the Player

The [package command](../tools/commands/package.py) builds the [Player](../tools/player) and its DLL locally. It requires a clean, committed checkout and an existing destination folder. Check that `git status --porcelain` prints nothing, then choose a folder outside the checkout.

```powershell
New-Item -ItemType Directory -Path 'C:\VR-builds\packages' -Force | Out-Null
python tools/vrdev.py package 'C:\VR-builds\packages'
```

The [packager](../tools/player_package.py) checks for stale binaries and verifies that the launcher embeds the exact manual DLL. It writes `DS2-VR-R48-<short-commit>.zip` locally and refuses to replace a different file with the same name. Publishing is a separate step.

Inside `DS2-VR/` you should find `DS2 VR Player.exe`, `Manual/version.dll`, [README.txt](player/README.txt), [LEIA-ME.txt](player/LEIA-ME.txt), `LICENSE.txt`, `NOTICES.txt` and `THIRD_PARTY.md`. Follow the guides inside your ZIP for instructions specific to that build.

### Verify an extracted package

For a download, compare the ZIP’s SHA-256 with the release notes before extracting it. From the extracted `DS2-VR` folder, run the [built-in check](../tools/player/main.cpp). It compares the manual DLL with the embedded copy and loads the page resources without opening the UI, starting Steam or installing the mod.

```powershell
$check = Start-Process -FilePath '.\DS2 VR Player.exe' -ArgumentList '--verify-package' -Wait -PassThru -WindowStyle Hidden -ErrorAction Stop
if ($check.ExitCode -ne 0) { throw 'The package failed verification.' }
```

Exit code `0` means the embedded assets passed this check. The [release checklist](https://github.com/petonexus/ds2-vr-releases/blob/main/RELEASING.md) covers the matching source archive, notices, hashes and manual checks.

### Review test plans in Dev

With `lab_dir` configured, run [`python tools/vrdev.py launcher --tests`](../tools/commands/launcher.py) to start a local server and open the Tests tab of the [developer launcher](../tools/launcher). Press Ctrl+C in the terminal to stop the server.

Live game sessions in Dev are specific to the maintainer’s test setup. They depend on a permission record and an external display reservation. The [local command guard](../tools/guard.py) enforces that setup’s workspace and authorship rules. It is optional, and a checkout does not install it. Contributors should follow [the contribution guide](../CONTRIBUTING.md) and use their own Git identity. The Player and standalone tests work independently of those controls. See [game progress and test data](SAVES.md) before a trial.

## Recognizing an earlier Player

The new Player can remove a previous installation without the old launcher. It checks the installed `version.dll` against the embedded DLL first. For earlier versions it consults the [verified builds](../tools/player/previous_builds.h) compiled into the Player. The game build list in `game.toml` serves a separate purpose.

Before packaging a successor, verify the earlier Player ZIP against its release checksum. Check that its `Manual/version.dll` matches both guides and the embedded DLL. Record its exact byte count, lowercase SHA-256 and a unique visible build label in the list. Reuse a single entry for identical DLLs. Never infer ownership from filenames, a local installation or a hash supplied by the browser.

Run `python tools/vrdev.py test '^(loader_player_actions|loader_player_server)$'` and exercise **Remove** followed by **Install** on an isolated stand-in. Check cancellation, a changed file and an unknown DLL. Confirm the new Player cannot launch the old DLL or overwrite it. Keep binaries outside the checkout.

## Source map

| Area | Responsibility |
| --- | --- |
| [src/core](../src/core) | Portable math, gestures and rules. The standalone suites compile a subset of this code. |
| [src/xr](../src/xr) | Headset poses, controllers and OpenXR session handling. |
| [src/render](../src/render) | Direct3D rendering, UI drawing and image processing. |
| [src/decima](../src/decima) | Game-specific types and engine integration. |
| [src/ds2](../src/ds2) | First-person behavior, image profiles, controls and the VR panel. |
| [src/loader](../src/loader) | Module startup, recording, measurement and reports. |
| [tools](../tools) | Build commands, launchers, packaging and diagnostics. |
| [tests](../tests) and [tools/tests](../tools/tests) | Native and Python checks. |
| [lab](../lab) | Source for test scenes, trials and image comparisons. |
| [game.toml](../game.toml) | Supported game build information. |
| [docs/LIVE.md](LIVE.md) | Control table used by CMake to generate the VR control guide. |

See [architecture](ARCHITECTURE.md) for layer boundaries and [contributing](../CONTRIBUTING.md) for review expectations.
