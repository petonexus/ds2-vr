# Contributing to Death Stranding 2 VR

You can help by describing a comfort issue, reducing a bug to a short input sequence, improving a test, or changing the C++ core. Use English for issues, code and pull requests.

## Describe the behavior

Search the open issues first. If you find a match, add any new steps there. Otherwise, open a bug report or a proposal. Give a small, spoiler-free example someone can try without the game.

For example, start with the stick centered. Open a menu, push the stick right, then close the menu while still holding the stick. The player should face the same direction until the stick returns to center and moves right again.

Keep reports and patches free of game files, extracted assets, decompiled code, saves, recordings, crash dumps and personal information. Use made-up samples in place of device logs.

## Try a change

1. Create a branch for one change. Follow the [build instructions](README.md#build-and-test) and check the existing tests first.
2. Pick a suite from [the list](README.md#what-you-can-work-on). Its test lives in `tests/unit/core/` and uses the same name with a `_tests.cpp` suffix.
3. For a bug, add a case that reproduces it. Call the case from the suite's `main`, rebuild, and confirm the expected failure. Use the existing `Check` or `Require` helper and describe the behavior in the failure message.
4. Make the smallest change that fixes the case. Use synthetic inputs with explicit units. Eye poses use meters, hand smoothing uses seconds, and grip events use milliseconds.
5. Rebuild, run all six suites and open a pull request. Link the issue if there is one. Include the compiler, test results and anything that still needs a headset check.

To iterate on the menu example, run just the snap turning suite after configuring the build.

```sh
cmake --build build --config Release --target snap_turn_tests
ctest --test-dir build -C Release -R "^snap_turn$" --output-on-failure --no-tests=error
```

Keep the core independent of the game, operating system and headset runtime. Contributions should be compatible with the [project license](LICENSE). If you use third-party work, include its source, author and license.
