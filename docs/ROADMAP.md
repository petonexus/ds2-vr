# Death Stranding 2 VR · Road to 1.0

**English** · [Português do Brasil](ROADMAP.pt-BR.md) · [Español](ROADMAP.es.md) · [简体中文](ROADMAP.zh-CN.md) · [日本語](ROADMAP.ja.md)

← [Project overview](../README.md) · [Docs](README.md)

**The goal for 1.0 is to finish the entire campaign comfortably in VR without ever needing a gamepad.** The buttons and sticks on the VR controllers are part of that experience.

This roadmap can change. I may add features, revisit priorities and reorder the work as I play, hear from testers and review contributions. The stages describe the current direction. There are no fixed release dates.

## Now · Alpha

An earlier R47 build was tested for about an hour in a headset. The [Alpha 2 test build](https://github.com/petonexus/ds2-vr/tree/c9efc5118cd32af2513774ae2776270e43d152a7) adds an FPS counter and a way to see the full picture when choices are cropped. Both changes still need headset testing.

| Priority | Next check | What success looks like |
| --- | --- | --- |
| Read and select choices | Check both the automatic full picture and the hand-by-ear gesture. | The text is legible in both eyes. One input selects one option and the previous view returns. Raising a hand alone selects nothing. |
| Investigate slowdowns around large groups of BTs | Revisit the area on the current build. Compare the approach, encounter and exit, including a pass without the mod. | We understand the cause and can repeat the route in a headset without prolonged stalls. |
| Start and end a session | Install, load, save, quit, resume and remove the mod. | The game and VR session close cleanly. Progress remains accessible with and without the mod. |

### What we know about the slowdown

In a test on R34, the game dropped from roughly 30 to 8 real stereo pairs per second for almost two minutes. Pauses lasted up to 170 ms. A similar drop occurred with no group in view. The cause is still unknown. We'll compare frame times and track original stereo pairs, generated frames and OpenXR submissions separately in VR.

## Next · Comfort and continuity

- **Picture and camera.** Investigate water that looks darker in one eye, lighting that follows the headset and disorienting camera cuts. Compare the same sequence in both scene modes.
- **Controls.** Move from a terminal to the map, return to first person, enter and exit vehicles, and regain control after pausing or reloading. Record any action that needs another device.
- **Compatibility.** Compare the same route across GPUs, headsets and runtimes. Prioritize the RTX 5070, cards with less VRAM and Radeon hardware. Publish tested configurations and observed limits. Minimum requirements remain open.

### Balance while walking and running

**Spreading both arms should give the same stability as holding both backpack straps.** Players should be able to brace before a balance warning, without squeezing the grips, and stay braced as long as their arms are spread.

Players who prefer the straps should be able to grab them near the chest even as the pack bounces during a run. Give each hand feedback when it catches a strap so players can grab it without tracking the moving pack.

Compare both gestures on the same route with the same load, walking and running. Try each before and during a loss of balance. A natural arm swing should not engage the brace, and spreading the arms for balance should leave the backpack on.

## In parallel · Immersion

### First, steer the board by leaning

Players currently steer the board with the left stick and can use gestures to boost and jump. The proposal is to let players lean left or right to control how sharply they turn.

1. Start from a comfortable neutral position. A small lean makes a gentle turn. Returning to center stops the turn.
2. Let players look around, crouch to boost and jump without steering by accident.
3. Give the stick priority for corrections. Compare straight runs, wide bends and tight turns, both seated and standing.

### Then, refine frequent gestures

| Gesture | Desired outcome |
| --- | --- |
| Check weight at the wrist | Show the load and carrying capacity. Match the game’s yellow and red load warnings and add a text cue so players can tell them apart without relying on color. |
| Use the private room | Stay in first person and look around freely during actions such as drinking. Make the room controls available again when the action ends. |
| Aim and switch targets | Try a little more inertia to give the weapon a sense of weight. Keep target changes responsive, shots accurate and two-handed aim steady. |
| Stow cargo | Feel when it's safe to release a case into the backpack without overreaching. Keep dropping and throwing distinct from stowing. |
| Collect and equip | Tell when the hand is within reach and when the item in hand can be equipped. |
| Reload by hand | If the magazine misses the opening, it should stop against the gun without passing through it. Once aligned, it should slide in with some resistance, lock into place and stay there when released. |
| Climb and fight | Reduce strain and unintended actions during repeated movements. Preserve alternatives on the VR controllers. |

If a gesture blocks progress or makes a required action uncomfortable, it becomes a priority for 1.0. Other immersion improvements can continue beyond that release.

## Beta · From the first session to the end of the campaign

Track headset coverage without spoilers and revisit any stretch that interrupted play or required help. Include loading a save, retrying after a failure and continuing in another session.

### 1.0 release criterion

Complete the main campaign in a headset on a documented setup using the VR controllers. Verify that mandatory choices are legible and that no known control, picture, performance or comfort issue prevents completion. Repeat the affected sections on the release candidate after fixes.

## How to help

Use the templates for a [compatibility result](https://github.com/petonexus/ds2-vr/issues/new?template=compatibility.md), [bug report](https://github.com/petonexus/ds2-vr/issues/new?template=bug_report.md) or [feature idea](https://github.com/petonexus/ds2-vr/issues/new?template=proposal.md). Successful runs help too. Write in English and include the build, hardware, action and outcome. If a gesture became tiring or you needed another controller, tell us which action and how you continued. Avoid spoilers and keep saves, recordings and personal data private.
