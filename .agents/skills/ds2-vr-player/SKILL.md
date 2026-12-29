---
name: ds2-vr-player
description: Use when changing or reviewing DS2 VR Player, Dev or VR panel text, localization, controls, setup advice, layout or packaging. Check English and Brazilian Portuguese with local stand-ins.
---

# Review Player, Dev and VR panel changes

Start with [AGENTS.md](../../../AGENTS.md) and [the Windows setup](../../../docs/BUILD.md). Identify which surface owns the action. Read the action handler before rewriting its label. A recommendation must match the options offered to that hardware.

## Trace the text

| Surface | Files to inspect |
| --- | --- |
| Player | [Page](../../../tools/player/player.html), [messages and events](../../../tools/player/player.js), [layout](../../../tools/player/player.css) |
| Dev | [Page](../../../tools/launcher/page.html), [Portuguese strings](../../../tools/launcher/ui_pt_br.json), [advice](../../../tools/launcher/advice.py) |
| VR guidance | [English control table](../../../docs/LIVE.md), [Portuguese copy](../../../src/ds2/panel_copy.cpp), [panel tests](../../../tests/unit/ds2) |
| Packaged instructions | [English](../../../docs/player/README.txt) and [Portuguese](../../../docs/player/LEIA-ME.txt) |

1. Verify first use in Portuguese and English, then with an unsupported or unavailable language. Expect English for the last two cases. Choose a different language and reopen with the same test profile. The saved choice should win.
2. Exercise the affected paths on an isolated profile with [Player stand-ins](../../../tests/loader/player_actions_tests.cpp) and [Dev fakes](../../../tools/tests/test_launcher.py). Never install into the game to review a label. Check a narrow window, long messages, disabled actions, keyboard focus and what moves after changing language. Watch for untranslated placeholders or duplicate controls.
3. For menus, distinguish analog navigation from D-pad input. Center the stick, keep the hand beside the same ear, then move that stick again. Both sides work in menus without Grip. For missing labels in a real-time scene, check the build. Alpha 2 can request a flat picture while the stick stays centered. Verify both eyes and neutral input before sending a direction. The original Alpha 1 lacks this feature.
4. Keep setup advice conservative. A previous play session is evidence for the recorded hardware and build only. Distinguish an unknown GPU from an unsupported one.
5. For FPS changes, check the switch under Picture in Player, Comfort → Picture and text in Dev and Settings → Frame stats in the Player headset panel. Start with the counter off. Reload both saved states. Check both eyes during a head turn, menu entry and return, and the wrist photo. Compare Original, Generated and Submitted independently. Use F6 for OFXR output.
6. For updates, follow [Recognizing an earlier Player](../../../docs/BUILD.md#recognizing-an-earlier-player). In a stand-in, test **Previous version → Remove → Install**, cancellation, a DLL changed after confirmation and a file from another mod. The new Player must preserve saves, backups, settings and all unrecognized DLLs.

## Choose checks from the root

```powershell
python -m unittest discover -s tools/tests -p 'test_launcher*.py'
python -m unittest discover -s tools/tests -p 'test_player_package.py'
python tools/vrdev.py test '^(controls|ear_pad|panel_first_steps|panel_language|panel_hint|loader_player_actions|loader_player_server)$'
python tools/vrdev.py test '^(scene_show|screen|hud_scan|region_ring|live_vr_return_choice_(window|around))$'
python tools/vrdev.py test '^(fps_meter|fps_card|fps_overlay|vr_photo|live_vr_return_fps_(plain|native|external))$'
```

Run the relevant groups. Include [package verification](../../../docs/BUILD.md#player-and-dev) for packaging changes when a local archive is requested. Record the surface, language, width, input method, outcome and any path that still needs a headset. Keep reports and screenshots local.
