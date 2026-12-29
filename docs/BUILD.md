# Windows development guide

New here? Start with [a first change](DEVELOPMENT.md) and the [repository instructions](../AGENTS.md).

To try tracking, pose math or input behavior without the Windows toolchain, use the [standalone C++ core](../README.md#build-and-test). That build has its own [CMake entry point](../cmake/core-only/CMakeLists.txt). It compiles the same source files as the Windows project and needs no headset, game or dependency downloads.

## Full development build

Use a Windows x64 machine with Git, Python 3.12 or newer, Visual Studio or Build Tools with **Desktop development with C++**, an MSVC toolset supporting C++23 for SafetyHook, a Windows SDK, CMake 3.28 or newer and Ninja. Install the English language pack for MSVC so Ninja can identify dependent headers. Run commands from the repository root.

For development and packaging, clone the code repository. The packaging tool reads the commit ID from Git. To work on a particular release, check out the full source commit linked in its notes. GitHub’s automatic source archives in the releases repository contain only the Player documentation.

```powershell
git clone https://github.com/petonexus/ds2-vr.git
Set-Location ds2-vr
```

1. Check the [local configuration example](../local.example.toml). Building and running standalone checks do not require a game installation. For local tools, create a private `local.toml` and set `lab_dir` to a separate writable folder outside the checkout. Keep machine paths and secrets private.
2. Review [the dependency list](../cmake/dependencies.cmake). The full build can download missing OpenXR, SafetyHook, Dear ImGui and Barlow inputs during configuration. For an offline build, prepare those dependencies first. With a configured external lab, the cache is in `<lab_dir>/deps`.
3. Check the toolchain. Review the individual results. A missing game path is expected on a machine used only for development.

```powershell
python tools/vrdev.py doctor
python tools/vrdev.py build
```

For a build without the game, a minimal local configuration looks like this. Choose a writable path on your own machine.

```toml
lab_dir = 'C:\VR-builds\lab'
```

The build command targets the development module. Each checkout has a separate build directory. Keep the source folder named `lab/` in the repository. It contains code for scenes, image comparison and trials. The external lab holds local builds, dependencies and evidence.

## Test prerequisites

Both `check` and `check unit` build the `dev` and `asan` configurations. Install the **C++ AddressSanitizer** component in Visual Studio for these checks. For a focused native test without AddressSanitizer, use `python tools/vrdev.py test '^core$'`.

The Python checks use NumPy and Pillow. Install them in the same interpreter or virtual environment used to run `vrdev.py`. The test runner starts isolated Python processes that ignore `PYTHONPATH`. Install Node.js for the JavaScript checks, which can otherwise be skipped. These dependencies apply to the development tools. The packaged Player runs on its own.

The full simulator checks use [xr-sim](../tools/simulator.py) from a non-elevated terminal. A first simulator build fetches its pinned source and applies the project's patch. An offline run requires the prepared simulator in `<lab_dir>/xr-sim` as well as the dependency cache in `<lab_dir>/deps`.

## Choosing a check

| Command or path | What it covers |
| --- | --- |
| [Standalone suites](../README.md#build-and-test) | Eight portable suites cover core behavior with synthetic inputs, including FPS and screen placement. No dependency fetch. |
| `python tools/vrdev.py test --list` | Configures the full Windows build and lists available cases. |
| `python tools/vrdev.py test '^core$'` | Builds and runs the selected native test. |
| `python tools/vrdev.py check unit` | Partial project check without a simulator or live session. |
| `python tools/vrdev.py test '^loader_player_server$'` | Checks the packaged interface and local server using a stand-in for Steam. |
| `python tools/vrdev.py check` | Builds both configurations, reuses eligible passing results and runs outstanding tests, including simulator cases. |
| `python tools/vrdev.py check all` | Runs all tool modules and native tests in both configurations, including simulator cases. |

For a focused pass over controls, onboarding and the Player, run `python tools/vrdev.py test '^(controls|panel_first_steps|loader_player_server)$'`.

If `game_dir` is missing, the project still checks consistency between the source and the hook map. The output explicitly marks executable verification as skipped. Only a matching local executable can verify the signatures against that game build. Neither form of `check` starts the real game.

A unit test can establish the controller state produced by a gesture. A simulator can show whether both eyes contain the intended image. Comfort, perceived latency and control feel require a person wearing the headset. State which of these you actually verified.

## Optional motion replays

The default build uses synthetic input for motion tests. Some test files also contain replay cases, and the separate `recorded_punches` suite needs local samples. These observations stay outside the source tree. The public checks and Player build work without them.

For supervised development, `replay_dir` in `local.toml` can point to a trusted, external folder containing the C++ inputs for each test layer. These files are compiled as code. Use only inputs you maintain yourself. The setting is passed to CMake as `DS2VR_REPLAY_DIR` and applies only to tests. Removing the setting switches back to the public cases. Report which set you used.

## Player and Dev

The [Player](../tools/player) packages the Windows launcher and the game module. To prepare a local Player archive, start from a clean, committed checkout, choose an existing output directory outside the repository and pass its path to the package command.

```powershell
python tools/vrdev.py package 'C:\VR-builds\packages'
```

The packaging command builds its targets, rejects stale artifacts, checks that the launcher embeds the manual DLL and writes a ZIP. It does not publish the archive. Use the README files inside the ZIP for instructions specific to that build.

The package contains `DS2 VR Player.exe`, `Manual/version.dll`, the English and Portuguese player guides, `LICENSE.txt`, `NOTICES.txt` and `THIRD_PARTY.md`. To check an extracted package without starting Steam or installing the mod, run the following from its `DS2-VR` folder. Check the downloaded ZIP against the release hash separately.

```powershell
$check = Start-Process -FilePath '.\DS2 VR Player.exe' -ArgumentList '--verify-package' -Wait -PassThru -WindowStyle Hidden
if ($check.ExitCode -ne 0) { throw 'The package failed verification.' }
```

The [release checklist](https://github.com/petonexus/ds2-vr-releases/blob/main/RELEASING.md) covers the matching source archive, notices, hashes and manual checks.

The [developer launcher](../tools/launcher) includes an interface for reviewing test plans. With `lab_dir` configured, run `python tools/vrdev.py launcher --tests` to open the Tests tab. This command starts a local server and opens its page. Press Ctrl+C in the terminal when finished.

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
