# Death Stranding 2 VR · Documentation

**English** · [Português](README.pt-BR.md) · [Español](README.es.md) · [简体中文](README.zh-CN.md) · [日本語](README.ja.md)

[Project](../README.md) · [Roadmap](ROADMAP.md) · [Player guide](https://github.com/petonexus/ds2-vr-releases)

**Check the build first.** The Player guide may cover a newer alpha. For a specific ZIP, use its bundled guide and the source commit linked in its release notes.

## First contribution

Try the [snap turn exercise](DEVELOPMENT.md#first-ten-minutes) with CMake and a C++20 compiler. No game or headset required. You can also report a test result or improve an instruction without compiling.

| Task | Start here |
| --- | --- |
| <img src="images/test.svg" width="22" height="22" alt="" align="center"> **Share feedback** | [Playtest guide](TESTING.md) · [Compatibility](https://github.com/petonexus/ds2-vr/issues/new?template=compatibility.md) · [Bug](https://github.com/petonexus/ds2-vr/issues/new?template=bug_report.md) · [Feature idea](https://github.com/petonexus/ds2-vr/issues/new?template=proposal.md) |
| <img src="images/build.svg" width="22" height="22" alt="" align="center"> **Find the code** | [Source map](BUILD.md#source-map) · [Architecture](ARCHITECTURE.md) |
| <img src="images/play.svg" width="22" height="22" alt="" align="center"> **Improve a gesture** | [Trace a controller input](ARCHITECTURE.md#follow-a-gesture) · [Check the controls](LIVE.md#control-table) |
| <img src="images/feedback.svg" width="22" height="22" alt="" align="center"> **Edit text** | [Interface files](ARCHITECTURE.md#interface-text-and-settings) · [Player checklist](../.agents/skills/ds2-vr-player/SKILL.md) · [Docs checklist](DEVELOPMENT.md#documentation-changes) |
| <img src="images/build.svg" width="22" height="22" alt="" align="center"> **Build on Windows** | [Set up](BUILD.md#full-development-build) · [Select a test](BUILD.md#choosing-a-check) · [Package the Player](BUILD.md#package-the-player) |
| <img src="images/roadmap.svg" width="22" height="22" alt="" align="center"> **Prepare a PR** | [Contribution guide](../CONTRIBUTING.md) · [Feature demo](../CONTRIBUTING.md#show-the-feature-in-action) · [Optional skills](DEVELOPMENT.md#optional-skills) · [PR template](../.github/pull_request_template.md) |

## Which files affect the build?

- The [control table](LIVE.md#editing-the-guide) supplies both the VR panel and Player. Preserve the row labels and check the Portuguese text and illustrations.
- The [English](player/README.txt) and [Portuguese](player/LEIA-ME.txt) guides ship in the ZIP. The [packaging tool](../tools/player_package.py) fills in the version and hashes. Check [both guides](../tools/tests/test_player_package.py) together.
- The [hook map](hooks/1.10.89.0.md) covers the game build in [game.toml](../game.toml). The [checker](../tools/signatures.py) compares the table with the code.

Before playing, [back up your saves](SAVES.md). Keep personal data, logs, captures and saves out of public issue reports. Follow the [security guide](../SECURITY.md) for sensitive issues.
