---
name: ds2-vr-test
description: Plan or run a DS2 VR playtest, prepare a headset rehearsal, or verify a gameplay, stereo or performance fix across offline checks, simulator trials and player observations. Use for a testing round or a hands-on test script. For a test suite alone use ds2-vr-check, and for saved evidence alone use ds2-vr-bench.
---

# Test a change from the player's point of view

Read [AGENTS.md](../../../AGENTS.md). Start with the tester's setup. A Player user can follow [the playtest guide](../../../docs/TESTING.md) with the instructions from their ZIP. A contributor without the game can finish a useful test offline.

## Define the test before running it

1. Name the build or commit, the behavior that should change and one nearby action to preserve. For source work, check the branch, staged and unstaged changes and new files. In a reused checkout, rebuild before using its binaries.
2. Write a short sequence with an observable failure. Include how the player entered the state, what was already held and how normal play should resume. For a fix, reproduce the failure with synthetic input when possible, then repeat on the candidate. Test the integrated build separately if it differs.
3. Choose the simplest test that can answer the question. Ask the person wearing the headset to check only what remains uncertain. For a plan request, deliver the steps without starting a session.

| Question | Where to start |
| --- | --- |
| Does the rule work? | [Core and Windows checks](../ds2-vr-check/SKILL.md). Select a focused case, then its neighbor. |
| Does the launcher save the choice and apply it? | [Player and Dev checks](../ds2-vr-player/SKILL.md). Check English and Brazilian Portuguese on stand-ins. Verify the [package](../../../docs/BUILD.md#verify-an-extracted-package) if testing a ZIP. |
| Do both eyes and controls survive a transition? | [Offline tools](../../../docs/TESTING.md#offline-tools). Use a matching simulator case and inspect what it asserts in each eye. |
| Has someone already captured this? | [Saved evidence](../ds2-vr-bench/SKILL.md). Match the build, scene, settings, coverage and cleanup before comparing. |
| Does the game respond? | [Game trials](../../../docs/TESTING.md#game-trials) in an authorized maintainer lab. For a controller action, verify the game's response as well as the input event. |
| Is it readable, comfortable or responsive in motion? | Give the tester a [short route](../../../docs/TESTING.md#one-short-route) in their language, with the relevant [Player or Dev steps](../../../docs/TESTING.md#mark-an-incident). |

Keep a request to test offline within that scope. Starting or controlling the game, changing an installation, accessing saves, recording someone or sending their data needs authorization for that action. Follow [save safeguards](../../../docs/SAVES.md). If a live prerequisite is missing, finish the independent checks and give the exact remaining exercise.

## Example of a focused retest

A player turns unexpectedly after leaving a menu. With the default snap angle, push the right stick to the left in the menu and hold it there while closing the menu. Center it, push left again and hold. Expect one 45° left turn on the second push only. Check ordinary right turns too.

- Reuse the [portable exercise](../../../docs/DEVELOPMENT.md#first-ten-minutes). Check whether the opposite direction is already covered. A synthetic `allowed` flag leaves the actual menu transition untested.
- For the headset, check the active mapping and turn angle. Give the player the same actions with their configured angle. Record whether the turn came on exit, on release or on the next push. Leave the hardware result open until the tester answers.

## Return a result someone can repeat

Use the [report outline](../../../docs/TESTING.md#report-the-result). Distinguish fresh, reused, skipped, failed and unrun checks. Keep the first failure even if a retry passes. Separate simulator observations, game trials, headset feedback and hypotheses. Give the smallest remaining test and what result would change the conclusion. Keep raw evidence local. Use [issue triage](../ds2-vr-issue/SKILL.md) for a redacted draft when requested.
