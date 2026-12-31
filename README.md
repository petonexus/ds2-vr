# ![Death Stranding 2 VR](docs/images/header.svg)

**English** · [Português](README.pt-BR.md) · [Español](README.es.md) · [简体中文](README.zh-CN.md) · [日本語](README.ja.md)

**Alpha 4**　Free, unofficial VR mod for *Death Stranding 2: On the Beach* on Steam. Carry cargo with both hands, check your wrist display and drive in first person.

Alpha 4 adds optional physical magazine insertion and improves the return to stereo. Assisted reloads remain available. This build still needs testing on a physical headset.

Open [Controls](docs/LIVE.md#customize-the-controllers) in Player to customize 13 inputs. Meta Quest is the default. Valve Index is experimental. You can undo swaps, reset each profile on your PC and share layouts as JSON. The new mappings still need headset testing.

In Player, open **Home → Headset and controllers → Menu button** to swap Menu with the left (L3) or right (R3) stick click. Save and restart the game. The left controller’s Menu button remains the default.

Open **Settings → Experimental → Ladder placement** in VR to try **Stabilized** or **Head aiming**. **Immersive** is still the default. This setting changes placement only.

The FPS counter is smaller and closer to the center. The mod reuses textures and checks for fresh text before it reframes dialogue choices. Stutters near BT swarms and on elevated roads are still under investigation.

**VR Controller Compatibility** is on by default in builds after Alpha 2.4. If the controllers vibrate but the menu ignores input after you close the Guide with **B**, check that the option is on in Player under **Home → Headset and controllers**. Save and restart the game if you change it.

Look at your left wrist to try the equipment wheel tutorial. Open **Menu → Guide** to skip or replay it.

**[▶ Watch the VR trailer on YouTube](https://youtu.be/k7Zs30qusLo)**

**Our focus is immersive first-person VR.** Our [goal for 1.0](docs/ROADMAP.md) is for you to play the entire campaign comfortably with just two VR controllers, using gestures, buttons and thumbsticks.

Dedicated **gamepad** support would need to come from the community. To contribute, [propose a control scheme](https://github.com/petonexus/ds2-vr/issues/new?template=proposal.md) and [submit a pull request for review](CONTRIBUTING.md#gamepad-support).

[FPS in VR](https://github.com/petonexus/ds2-vr-releases#fps-in-vr) · [Reading scene choices](https://github.com/petonexus/ds2-vr-releases#reading-a-choice) · [Updating Player](https://github.com/petonexus/ds2-vr-releases#remove-or-update)

## Choose your starting point

| I want to… | Start here |
| --- | --- |
| <img src="docs/images/play.svg" width="24" height="24" align="center" alt="">&nbsp;**Play in VR** | [Player guide](https://github.com/petonexus/ds2-vr-releases#install-and-play) · [Releases](https://github.com/petonexus/ds2-vr-releases/releases) · [Controls](docs/LIVE.md) |
| <img src="docs/images/roadmap.svg" width="24" height="24" align="center" alt="">&nbsp;**Explore plans** | [Roadmap to 1.0](docs/ROADMAP.md) · [Known issues](https://github.com/petonexus/ds2-vr-releases#known-issues) |
| <img src="docs/images/test.svg" width="24" height="24" align="center" alt="">&nbsp;**Test the mod** | [Playtest guide](docs/TESTING.md) · [`$ds2-vr-test` skill](.agents/skills/ds2-vr-test/SKILL.md) · [Report compatibility](https://github.com/petonexus/ds2-vr/issues/new?template=compatibility.md) · Successful tests help too. |
| <img src="docs/images/feedback.svg" width="24" height="24" align="center" alt="">&nbsp;**Give feedback** | [Search issues](https://github.com/petonexus/ds2-vr/issues) · [Report a bug](https://github.com/petonexus/ds2-vr/issues/new?template=bug_report.md) · [Suggest a feature](https://github.com/petonexus/ds2-vr/issues/new?template=proposal.md) |
| <img src="docs/images/build.svg" width="24" height="24" align="center" alt="">&nbsp;**Contribute** | [First steps](docs/DEVELOPMENT.md) · [Build and test](#build-and-test) · [Skills](docs/DEVELOPMENT.md#optional-skills) |

> [!IMPORTANT]
> [Back up your saves](docs/SAVES.md) before playing. Some scenes crop choice text. Avoid confirming an option you can’t read.

> [!WARNING]
> **Alpha 2 VRAM** · We recommend **16 GB or more**. Flicker, visual glitches and stuttering are possible at any capacity. With **12 GB to under 16 GB**, start with [Ultra Performance](https://github.com/petonexus/ds2-vr-releases#ultra-performance) on **Low**. With **10 GB to under 12 GB**, those settings are experimental. Cards under 10 GB are untested and currently discouraged.
>
> With **everything on Low** at 72 Hz, VRAM use across the RTX 4080 SUPER 16 GB **averaged 8.07 GiB** and **peaked at 8.31 GiB**. An 8 GB card is still untested. If play feels smooth, [raise one setting at a time](https://github.com/petonexus/ds2-vr-releases#fine-tune-the-picture) and repeat the same route.
>
> If you try a 10 GB or 12 GB card, [tell us how it went](https://github.com/petonexus/ds2-vr/issues/new?template=compatibility.md). Successful tests help too.

<details>
<summary><strong>Compatibility, hardware and languages</strong></summary>

- An earlier R47 build (`aa9eb66`) covered about an hour in a headset. The full campaign and minimum GPU requirements are still unverified.
- **Earlier R47 setup.** Steam `1.10.89.0`, Windows 11, RTX 4080 SUPER 16 GB, Quest 3 at 90 Hz, VDXR and Touch controllers. Radeon support is experimental. Intel GPUs are unsupported.
- Two short [Alpha 2 runs at 72 Hz](https://github.com/petonexus/ds2-vr-releases#tested-setup) used Ultra Performance on the same GPU.
- **Player and VR panel.** English and Brazilian Portuguese. Check the release notes for your exact build before installing.

</details>

## Build and test

Run the eight standalone test suites from the repository root with CMake 3.20+ and a C++20 compiler. No game, headset or OpenXR installation required.

```sh
cmake -S cmake/core-only -B out/core -DCMAKE_BUILD_TYPE=Release -DBUILD_TESTING=ON
cmake --build out/core --config Release
ctest --test-dir out/core -C Release --output-on-failure --no-tests=error
```

[Docs](docs/README.md) · [Full Windows build](docs/BUILD.md) · [Source map](docs/BUILD.md#source-map) · [Contribution guide](CONTRIBUTING.md)

---

[**Petonexus**](https://github.com/petonexus) · [GPL-3.0-or-later](LICENSE) · [Third-party notices](THIRD_PARTY.md) · [Game license](https://store.steampowered.com/eula/3280350_eula_0)
