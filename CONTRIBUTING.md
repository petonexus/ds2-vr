# Contributing to Death Stranding 2 VR

Help is welcome from players, testers, translators and developers. You can make a useful contribution without owning a headset. Please write issues, code comments and pull requests in English. Keep reports spoiler-free.

## Share a compatibility result

Check the [Player guide](https://github.com/petonexus/ds2-vr-releases) before installing. If you tested in a headset, [share your setup](https://github.com/petonexus/ds2-vr/issues/new?template=compatibility.md) even if nothing went wrong. Include the exact mod build and how long you played. A simulator result or a launch on the monitor cannot establish comfort in a headset.

For a short test on a new GPU, start at **Light** with external frame generation off. If that works comfortably, repeat the same walk at **Medium**, keeping the render scale and headset rate unchanged. State which settings you actually tried. Please stop if you feel uncomfortable.

## Report a problem

[Search open and closed issues](https://github.com/petonexus/ds2-vr/issues?q=is%3Aissue) first. If you can reproduce an existing problem, add a short example to that discussion. For a new problem, use the [bug report form](https://github.com/petonexus/ds2-vr/issues/new?template=bug_report.md).

- Include the mod version, game build, which launcher you used, and the smallest sequence of steps that reproduces the problem.
- For a picture problem, add the headset, connection, OpenXR runtime, GPU, VRAM, driver, actual Hz, generation mode, multiplier, profile, render scale, output limit and affected eye. Distinguish real stereo pairs/s from generated output. For a cropped choice, include scene mode and whether facing forward changes the crop.
- For a control problem, name the controller, hand, button and screen. For a calculation, give a short sequence of sample values with units.
- Explain the expected and observed results. If you have a reliable workaround, include it.

In VR, **Settings → Report → Mark problem now** adds a marker when available. Use **Problems** in the Player to save a local report before launching again. Keep the ZIP private.

Keep saves, raw recordings, game files, extracted assets, decompiled code, crash dumps, personal paths and account identifiers out of issues and pull requests. Replace real tracking data with synthetic examples. Review any short log excerpt before sharing it. See [Security](SECURITY.md) for sensitive reports.

## Suggest a feature

Read the [roadmap](docs/ROADMAP.md) for current priorities. Ideas beyond it are welcome. Use [Feature idea](https://github.com/petonexus/ds2-vr/issues/new?template=proposal.md) to describe one moment that could be easier in VR. Include an interaction that should keep working and a way to check the improvement. Discuss large changes before implementing them. The project currently reviews optional features as changes to the source tree.

## Gamepad support

Our priority is immersive first-person VR with two motion controllers. Dedicated gamepad support is outside the current roadmap and depends on a community implementation.

If you want to build it, [propose a control scheme](https://github.com/petonexus/ds2-vr/issues/new?template=proposal.md) for discussion. In your pull request, [show the same action](#show-the-feature-in-action) with both input methods. For example, pick up cargo with the gamepad, then show that the existing VR gesture still works. Flag anything you couldn't test.

## Show the feature in action

For a new feature or a change players can see or feel, include a demonstration in the pull request. Show what you did and what happened. Say whether you used a headset, a simulator or an automated test.

- For gestures, controls or visual changes, link a **short video** on YouTube or another platform. Show the input and the response. Add a timestamp if the clip covers several changes.
- If a video is impractical or the change is hard to see, give reviewers a reproducible test. Include the steps or command, the expected result and what you observed. For a performance change, compare the same scene and settings before and after.

If you share a video, put the link in the pull request description and check that reviewers can open it. Keep media files out of Git. Share only material you have permission to show. Remove spoilers, account names, notifications and personal details. Keep raw tracking data and diagnostic recordings private.

## Make a change

The [development workflow](docs/DEVELOPMENT.md) walks through a player report and shows which checks to run. If you use a coding agent, start with [AGENTS.md](AGENTS.md). The [optional skills](docs/DEVELOPMENT.md#optional-skills) also work as manual checklists.

1. Fork the project and create a branch for one change. Link the issue if one exists.
2. Pick the smallest area that owns the behavior. See the [source map](docs/BUILD.md#source-map).
3. For a bug, try to reproduce it with synthetic inputs. Add a focused regression test when possible. Record the failure you observed before the fix.
4. Run the checks relevant to the change. Record results and remaining checks. For code changes, include the compiler and configuration. Distinguish a simulator observation from a headset test.
5. Use the [pull request template](.github/pull_request_template.md) to submit your branch to `petonexus/ds2-vr:main`. Keep unrelated edits separate, use your own Git identity and retain existing attribution.

If you edit interface text, check English and Brazilian Portuguese. Keep labels readable in a small window and verify keyboard focus when an action disappears. If you edit a heading or button, preserve its accessible name.

## Try a change without the game

Try the [snap-turn exercise](docs/DEVELOPMENT.md#first-ten-minutes). It extends an existing test to cover holding the stick left as a menu closes. The guide gives sample inputs, expected results and commands to run the focused test and all eight portable suites.

Use meters for pose positions and milliseconds for grip events. Keep the standalone code independent of the game, operating system and headset runtime. For changes to rendering, the loader, launchers or game integration, see [Windows checks](docs/BUILD.md#choosing-a-check).

## Licensing

Contributions should be compatible with the [project license](LICENSE). Include source, version, author, license and intended use for any new third-party material in [THIRD_PARTY.md](THIRD_PARTY.md). Only submit material you have permission to share.
