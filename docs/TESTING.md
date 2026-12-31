# Playtest DS2 VR

[Teste no visor em português](DEVELOPMENT.pt-BR.md#teste-no-visor) · [Development](DEVELOPMENT.md) · [Offline tools](#offline-tools) · [Game trials](#game-trials) · [Read a saved run](#read-a-saved-run) · [Testing skill](../.agents/skills/ds2-vr-test/SKILL.md)

**Play normally first.** Pick one thing to watch for. If it happens, note the action just before it, what changed and how you got back to playing. Leave anything you missed blank. A useful first report can be as small as “After closing the map I turned left once, before I moved the stick again.”

| What you have | Where to start |
| --- | --- |
| Player and a headset | Use the guide in your ZIP and the route below. No compiler, Dev launcher or recording required. |
| Source checkout, no game | Try the [offline tools](#offline-tools). A simulator can exercise the mod with a stand-in game. |
| Permission to read an existing Dev session | [Read the saved run](#read-a-saved-run) before requesting another session. |
| Configured maintainer lab | Choose a [game trial](#game-trials) for a repeatable engine check or a [Dev rehearsal](#mark-an-incident) for the person wearing the headset. |

## One short route

**Player uses your regular saves.** Before playing, close the game, check your Steam account, wait for cloud sync and [back up your progress](SAVES.md#before-the-first-vr-session). Stop on unexpected progress, a failed backup or an unknown DLL. For an existing campaign use **Continue**. In Dev, verify the isolated test copy first. Finish Dev cleanup before switching back to Player.

1. **Settle in.** Record the build and current settings. Face forward, choose **Settings → Recenter** and wait for confirmation. Note shader preparation and the first transition separately from steady play.
2. **Find a reference.** Stand near a sign with a distant object behind it. Look straight ahead, turn slowly both ways, then walk past it. Check the letters, edges and depth in each eye. Note which eye, direction and movement reveal a problem, and whether facing forward clears it.
3. **Leave and return.** Open the map or a familiar menu, move one selection, cancel and return to walking. Check that the stereo view returns, the first intended input works and no action repeats. For a D-pad prompt, [center the stick before using the ear gesture](LIVE.md#menus-and-the-d-pad). Never confirm a choice you cannot read.
4. **Follow the change.** Pick one row below. Try to finish with VR controllers alone. If you need a different device, record the first action that required it. Stop if uncomfortable. Exit through the game menu and wait for shutdown.

| Focus | Try during normal play | What to check on return |
| --- | --- | --- |
| [Cargo](../tools/launcher/rehearsals/body-cargo.json) and [wrist](../tools/launcher/rehearsals/wrist.json) | Compare weight and case count before loading, after stowing and after unloading the same case. | The wrist updates, the view clears and a free hand can grip a strap. |
| [Wheel and tools](../tools/launcher/rehearsals/tools.json) | Open the wheel, center the stick, select a tool and cancel its preview. | No item spent, stray turn or stuck input. |
| [Two hands](../tools/launcher/rehearsals/weapons.json) | When appropriate, aim, add support, release, reload and holster. | Check both hands, ammunition and whether ordinary grabs work again. |
| [Rides](../tools/launcher/rehearsals/truck-bike.json) | Enter, look around, steer, stop and dismount. | Check seat height, both eyes, then standing height and walking controls. |

For a longer test, follow [one delivery](../tools/launcher/rehearsals/delivery.json) on a test copy. For a casual session, use the six questions in [Play normally](../tools/launcher/rehearsals/play.json) afterwards. The [catalog](../tools/launcher/rehearsals) includes English and Brazilian Portuguese. Pick the plan available in your build.

## Mark an incident

### Player

1. As soon as practical, open **Settings → Report → Mark problem now** in VR. Check the marks count and note how many seconds earlier the issue occurred.
2. If you need more detail on a repeat, select **Detailed recording → This session** beforehand and check the status. This records data including hand motion.
3. For a local report choose **Create report → Save ZIP** before the next launch. The ZIP includes at most one recording part. Read `relatorio.txt` locally and keep the ZIP private. See [the Player guide](player/README.txt) under “If something goes wrong”.

### Dev

1. With an external lab, `python tools/vrdev.py launcher --tests` opens the local Tests page. In **Session**, enable **Show development options** if needed and preview **Headset rehearsal**. Opening the game requires the [maintainer setup](BUILD.md#review-test-plans-in-dev) and authorization.
2. In VR use **This Run → Rehearsals** to switch ready plans. Mark observed items **OK** or **NOT OK**. Write down the plan, step ID and approximate delay to the mark. Earlier marks persist across sessions. Check this run's timed marks before attributing a failure.
3. End the session and verify cleanup. Ctrl+C stops the page server only. If editing a [rehearsal](../tools/launcher/rehearsals/README.md), keep IDs in the same order in both languages, omit marks and bump the revision when changing a previously loaded plan.

### Video

If recording is requested, check a short OBS clip for framing and audio first. Use Window Capture with the exact title `DS2 VR recording` when available. It shows a stabilized single eye and may omit overlays. A desktop crop or clean recording cannot establish what appeared in both eyes. Player users control OBS manually. With **Record with OBS** in Dev, keep the launcher open and verify recording in OBS. Keep clips private and measure speed on a separate pass without capture.

## Compare two settings

Use the same stretch of play, route direction and pace. Keep the headset Hz, per-eye output, profile, render scale, frame generation and external layers fixed except for the one change under test. Record the active mode and any fallback. Repeat A after B if comfortable. Separate standing still, turning, walking and recovery after a menu. For a hitch, note the approach, the event and the exit.

Enable **Picture → Show FPS in VR** in Player. Close the panel and wait about a second in first person. Record [Original, Generated and Submitted](LIVE.md#fps-in-vr) together with actual OpenXR Hz. Submitted includes repeats. The three rates overlap, so never add them. With OFXR, keep the F6 reading separate. Leave unavailable values blank. A long gap between two pairs cannot establish a sustained low rate.

## Report the result

Copy just the fields you observed into a local draft. Use the [compatibility template](../.github/ISSUE_TEMPLATE/compatibility.md) for a setup that worked or failed, and the [bug template](../.github/ISSUE_TEMPLATE/bug_report.md) for a reproducible defect.

| Field | Include |
| --- | --- |
| Build and setup | Mod version or commit, game build, Player or Dev, Windows, GPU, VRAM, driver, headset, connection, OpenXR runtime, actual Hz and controllers. |
| Test | Settings, route, action just before the event, expected and observed behavior, repetitions, duration and recovery. |
| Evidence | Separate automated checks, stand-in, real game with simulated headset and physical headset. Include the affected eye or hand, timing and readings when relevant. |
| Open question | What you skipped, what you could not observe and one action that would distinguish the remaining explanations. |

Keep paths, account details, saves, raw logs, dumps, recordings, screenshots, support ZIPs and story details out of public reports. Keep local evidence IDs in private notes. See [security reporting](../SECURITY.md) for sensitive issues.

## Offline tools

Run from the source root. With just CMake 3.20+ and C++20, try [one snap turn](DEVELOPMENT.md#first-ten-minutes) and the [eight portable suites](../README.md#build-and-test). For Windows tools, follow [Build](BUILD.md#full-development-build) and [test prerequisites](BUILD.md#test-prerequisites). Use an external `lab_dir` in private `local.toml`. The tracked [lab](../lab) contains source. You can omit `game_dir`. Initial configuration and simulator setup can download dependencies.

Each command below starts with `python tools/vrdev.py`. Pick the row that answers your question. The game stays closed.

| Command | What to look for |
| --- | --- |
| `doctor` and `test --list` | Check the toolchain, lab and exact test names. The list labels simulator cases `sim`. |
| `test '^ear_pad$'` and `test '^ear_pad$' asan` | Exercise the same input transitions in dev and AddressSanitizer. Investigate an empty selection. |
| `sim` and `lab` | Prepare xr-sim in a non-elevated terminal. The [scripted tour](../lab/tour.txt) saves pairs for neutral, turned, crouched and reaching poses in a small 3D scene. Inspect both eyes in the printed folder. |
| `test '^live_vr_return_menus$'` | Run the [stand-in](../tests/live/CMakeLists.txt) through menus and back. Use the [choice and FPS cases](DEVELOPMENT.md#worked-example) for eye markers, panel transitions or overlay placement. |
| `check unit`, `check` or `check all` | Choose partial coverage, regression with reuse or a fresh run. Check the dev, ASan, Python, limits and signatures summaries. A missing executable can skip game-build verification. Report `kept` separately from `ran`. |

For an input fix, use synthetic poses first. [Optional motion replays](BUILD.md#optional-motion-replays) compile as C++ and require your own trusted fixtures. If the `test` entry in `python tools/vrdev.py help` offers `--replays`, run `python tools/vrdev.py test --replays` and repeat with `asan` appended. Otherwise select matching cases from `test --list`. Keep a synthetic run for contributors without fixtures.

For deeper regression work, [`mutate`](../tools/commands/mutate.py) flips individual comparisons or booleans changed since `origin/main` in a temporary lab copy. Use it selectively after a clean baseline. A surviving change suggests a missing assertion or an equivalent expression. Investigate it separately from invalid builds and timeouts.

To check the workflow with temporary data, use the [Python prerequisites](BUILD.md#test-prerequisites). The first two commands exercise the launcher and evidence analysis. The last also runs through the trial catalog with stand-ins and can take longer.

```powershell
python -m unittest tools.tests.test_launcher_rehearsal tools.tests.test_rehearsal_coverage
python -m unittest tools.tests.test_bench tools.tests.test_bench_audit tools.tests.test_bench_review tools.tests.test_bench_pairs
python -m unittest tools.tests.test_trial
```

## Game trials

**The real game runs even with a simulated headset.** These trials require a configured maintainer lab. Offline, `python tools/vrdev.py game trials` reads the [trial descriptions](../lab/trials) without starting anything. In a lab you may read, use `python tools/vrdev.py bench scenes` for manifests and `python tools/vrdev.py bench plan smoke@slope reach@slope` to preview independent jobs. Substitute an available scene that meets each trial's preconditions. An empty lab is normal.

1. State what would fail before joining the queue. Choose [smoke](../lab/trials/smoke.py) for depth, [same](../lab/trials/same.py) for matching views at zero eye separation or [reach](../lab/trials/reach.py) for arm motion. For frame pacing use [cadence](../lab/trials/cadence.py) or [sustained](../lab/trials/sustained.py) under their specified conditions, without pictures.
2. Proceed only with the owner's authorization covering the run, a valid local permission record, available display, intended profile and [isolated saves](SAVES.md#for-contributors). Respect the shared queue. Stop on occupied windows, manual closure, expired permission or uncertain isolation. Leave other sessions, reservations and saves alone.
3. For an authorized trial, `python tools/vrdev.py game try smoke --scene slope` builds this checkout, queues, opens or reuses the game and returns one JSON result. Substitute the selected trial and scene. Use `--keep` with a numeric issue ID to retain evidence. Choose `--full` for detail or `--burst` for an extra 12 half-size smoke pairs. Review the burst separately with `bench visual`. For independent jobs, `game batch` takes the same arguments as `bench plan` and can reorder scenes. Run ordered comparisons individually.
4. Read `outcome`, `why`, `coverage` and `cleanup`. Follow `evidence` to `result.json` and, when available, `sheet.html`. Verify the trial commit, DLL, host commit, scene and effective settings. Inspect both eyes yourself for framing and artifacts. A depth check cannot establish legibility.

The simulator normally checks for an existing outbound block. When the owner permits the game's own offline start, use
`game standing "<owner's words>" --until <ISO-time-with-zone> --game-offline` for that window and choose a named scene.
Before each launch the lab checks that every settings file in the private profile has a single disabled AutoLogin entry.
Steam and the game can still use the network. This option changes no firewall rules and does not apply to headset sessions.
Finish with `game close`, verify `audit.json` and revoke the temporary grant with `game standing off`.

If a previous Player is installed, a timed simulator session can temporarily replace it when
`simulator_player_sha256` in `local.toml` matches its exact lowercase digest and the Player updater recognizes the file.
The installer verifies a copy in the lab before replacing the DLL. Removal puts that file back and checks its digest.
After an interruption, close the owned game first and use `python tools/vrdev.py remove` to complete recovery.
Keep the lab copy and installation record if verification fails or another program has changed the DLL.

| Trial exit | Interpretation |
| --- | --- |
| 0 · `passed` | Credit only the recorded expectations and judged views. `diagnostic` means no trial-specific assertion or judged view. Stop on cleanup trouble even after a pass. |
| 1 · `failed` | Inspect the first failed expectation or view and its context. Preserve the original evidence for the retest. |
| 2 · `unknown` | Evidence was insufficient. Identify the missing sample or view. |
| 3 · `broken` | Check setup, scene, script and session state before blaming the change. |

Read `batch_stop` if the batch ended early. At session end check `audit.json` for changes to the installation or saves and report discrepancies. Never restore a save or restart a closed session to clear an error.

## Read a saved run

Start with [the offline bench](../.agents/skills/ds2-vr-bench/SKILL.md). Use `python tools/vrdev.py bench --help` for the commands in your checkout. In the examples below, prepend `python tools/vrdev.py bench`. Replace `RUN` with a session ID from `handoff` or `history`, and `TRIAL` with a full `RUN/NNN-trial` ID. Player support ZIPs and Dev runs use different formats.

| Question | Read-only command and interpretation |
| --- | --- |
| Which result belongs to this change? | `history --limit 8` and `audit --limit 12` distinguish explicit checks, diagnostic runs and cleanup failures. Use `stability` for mixed native results. |
| When did a Dev step fail? | `incident RUN` lists timed marks. Check gaps and allow for time spent opening the panel. OBS has a separate clock. |
| Is the problem visible? | `visual TRIAL` reviews compatible saved eye comparisons or bursts. `poses TRIAL` shows captured tracking. Exit 0 means data was available. A gap can hide a flash or a missing hand. |
| Did timing change? | `performance RUN --samples` shows readings by configuration. Use `headset-pairs RUN --samples` for fresh and reused pairs with frame generation off in first person, or `cadence TRIAL --windows` to replay sampled delivery checks. Note missing samples and recording overhead. |
| Can we compare A and B? | `compare A B` takes two full trial IDs. Stop if `comparable` is false. Otherwise report both values, B minus A, units and the changed variable. For repeated trials see `compare-series --help` and check the A/B/A reversal. |

**Example with two marks.** Suppose `motion` from the [FPS rehearsal](../tools/launcher/rehearsals/fps.json) appears at 42 and 70 seconds. Run `python tools/vrdev.py bench incident RUN --mark motion` for the latest mark. With complete samples, the window runs from 55 to 75 seconds. Use `python tools/vrdev.py bench incident RUN 42` for the earlier window, 27 to 47 seconds. Time starts at the first telemetry sample. A mark locates the report. The exact hitch duration can fall between samples.

For a closer look, choose the tool that matches the recorded data.

- Use [`python tools/pair_arrivals.py RUN_FOLDER --from 20 --to 40`](../tools/pair_arrivals.py) with a local folder containing `headset.jsonl` and pair timing data. Check the sequence of original pairs around a hitch. Use `trace-pairs`, `pair-flow` or `perf-window` only with their matching traces.
- Where local bench help lists them, use `performance RUN --start 20 --end 40 --samples` for a route segment or `wrist RUN --samples` for cargo state changes. Confirm legibility and color changes in the headset.
- Keep a replay's verdict separate from the original. The optional `note` and `report latest` commands write files, so skip them in a read-only review.
