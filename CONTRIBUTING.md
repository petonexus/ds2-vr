# Contributing to Death Stranding 2 VR

Help is welcome from players, testers, translators and developers. You can make a useful contribution without owning a headset. Please write issues, code comments and pull requests in English. Keep reports spoiler-free.

## Share a compatibility result

Check the [Player guide](https://github.com/petonexus/ds2-vr-releases) before installing. If you tested in a headset, [share your setup](https://github.com/petonexus/ds2-vr/issues/new?template=compatibility.md) even if nothing went wrong. Include the exact mod build and how long you played. A simulator result or a launch on the monitor cannot establish comfort in a headset.

For a short test on a new GPU, start at **Light** with external frame generation off. If that works comfortably, repeat the same walk at **Medium**, keeping the render scale and headset rate unchanged. State which settings you actually tried. Please stop if you feel uncomfortable.

## Report a problem

[Search the open and closed issues](https://github.com/petonexus/ds2-vr/issues) first. If you can reproduce an existing problem, add a short example to that discussion. For a new problem, choose **Bug**.

- Include the mod version, game build, which launcher you used, and the smallest sequence of steps that reproduces the problem.
- For a picture problem, add the headset, connection, OpenXR runtime, GPU, VRAM, driver, actual Hz, generation mode, multiplier, profile, render scale, output limit and affected eye. Distinguish real stereo pairs/s from generated output. For a cropped choice, include scene mode and whether facing forward changes the crop.
- For a control problem, name the controller, hand, button and screen. For a calculation, give a short sequence of sample values with units.
- Explain the expected and observed results. If you have a reliable workaround, include it.

In VR, **Settings → Report → Mark problem now** adds a marker when available. Use **Problems** in the Player to save a local report before launching again. Keep the ZIP private.

Keep saves, recordings, game files, extracted assets, decompiled code, crash dumps, personal paths and account identifiers out of issues and pull requests. Replace real tracking data with synthetic examples. Review any short log excerpt before sharing it. See [Security](SECURITY.md) for sensitive reports.

## Suggest a feature

Read the [roadmap](docs/ROADMAP.md) for current priorities. Ideas beyond it are welcome. Use [Feature idea](https://github.com/petonexus/ds2-vr/issues/new?template=proposal.md) to describe one moment that could be easier in VR. Include an interaction that should keep working and a way to check the improvement. Discuss large changes before implementing them. The project currently reviews optional features as changes to the source tree.

## Make a change

The [development workflow](docs/DEVELOPMENT.md) walks through a player report and shows which checks to run. If you use a coding agent, start with [AGENTS.md](AGENTS.md). The [optional skills](docs/DEVELOPMENT.md#optional-skills) also work as manual checklists.

1. Fork the project and create a branch for one change. Link the issue if one exists.
2. Pick the smallest area that owns the behavior. See the [source map](docs/BUILD.md#source-map).
3. For a bug, try to reproduce it with synthetic inputs. Add a focused regression test when possible. Mention the expected failure before the fix.
4. Run the checks relevant to the change. Record the compiler and configuration, observed results and any remaining checks. Distinguish a simulator observation from a headset test.
5. Open a pull request. Keep unrelated edits separate, use your own Git identity and retain existing attribution.

If you edit interface text, check English and Brazilian Portuguese. Keep labels readable in a small window and verify keyboard focus when an action disappears. If you edit a heading or button, preserve its accessible name.

## Try a change without the game

Follow the [standalone build](README.md#build-and-test). For example, add a case to [snap turning](tests/unit/core/snap_turn_tests.cpp) where a stick stays held while a menu closes. Check that another turn requires releasing the stick. Then run that suite, followed by all six.

```sh
cmake --build out/core --config Release --target snap_turn_tests
ctest --test-dir out/core -C Release -R "^snap_turn$" --output-on-failure --no-tests=error
cmake --build out/core --config Release
ctest --test-dir out/core -C Release --output-on-failure --no-tests=error
```

Use meters for pose positions and milliseconds for grip events. Keep the standalone code independent of the game, operating system and headset runtime. For changes to rendering, the loader, launchers or game integration, see [Windows checks](docs/BUILD.md#choosing-a-check).

## Licensing

Contributions should be compatible with the [project license](LICENSE). Include source, version, author, license and intended use for any new third-party material in [THIRD_PARTY.md](THIRD_PARTY.md). Only submit material you have permission to share.
