DS2 VR   |   {release}   |   {commit}
Alpha 4 · Manual reloads and stereo recovery   |   A free, unofficial mod for Death Stranding 2 on Steam
Instruções em português no arquivo LEIA-ME.txt

WHAT CHANGED IN ALPHA 4
Back up your saves before playing.
Alpha 4 adds optional physical magazine insertion and improves the return to stereo. Assisted
reloads remain available. This build still needs testing on a physical headset.
Open Controls in Player to change buttons, triggers, grips and sticks.
Meta Quest is the default. Valve Index is experimental. Both profiles still need headset testing.
To change just the Menu button, see MENU BUTTON.
With the game closed, try Picture → Intermediate for a mix of quality and performance settings.
The FPS counter measures original pairs, generated frames and submissions over the same interval.
You can brace before a warning and collect crystals without walking. See BALANCE AND CARGO.
In Head aiming mode, look up to check the top of a ladder while keeping its base in place.
Stutters around BT swarms and on elevated roads remain under investigation.

VRAM MEASURED IN ALPHA 2
16 GB or more   Recommended for the best experience. Flicker, visual glitches and stuttering can still occur.
12 to under 16 GB   Start with Picture → Ultra Performance and Low graphics.
10 to under 12 GB   Experimental only. Try the same settings.
Under 10 GB   Untested and currently discouraged.

With everything on Low at 72 Hz, the RTX 4080 SUPER 16 GB averaged 8.07 GiB of VRAM and peaked at 8.31 GiB.
We measured the entire GPU in a short test with Ultra Performance and the experimental Performance image mode.
Other scenes may use more VRAM. We have yet to test an 8 GB card.
If play feels smooth, raise one setting at a time and repeat the same route. See ULTRA PERFORMANCE below.

If you try a 10 GB or 12 GB card, tell us what worked and what went wrong. Include the settings you used.
Reply to your test invitation or fill out the compatibility form in English.
https://github.com/petonexus/ds2-vr/issues/new?template=compatibility.md

WHAT TO EXPECT
To see the counter, enable Picture → Show FPS in VR and save. Close the panel and wait about a second.
Check both eyes while turning. After a menu, wait for fresh numbers before comparing the same stretch of road.

About an hour in a headset on an earlier R47 build (aa9eb66) covered a delivery, combat, the map and a manual save.
That run used the same GPU, a Quest 3 at 90 Hz, Virtual Desktop OpenXR and Touch controls.
The full campaign remains untested.
No minimum GPU is confirmed. The RTX 5070 and Radeon still need testing. Intel graphics are unsupported.
Some scenes cut off choice text, even in Window mode. If only the D-pad appears, try the steps below.
Avoid confirming a choice you cannot read.
At the main menu, close the VR Guide with B if it is open. Keep your left hand down, move the left stick
up or down and press A on the right controller to confirm.
VR Controller Compatibility is on by default. You can still use an Xbox controller.
If the menu won't respond, check that the option is on in Player under Home → Headset and controllers.
If another device stops responding, try disabling compatibility. Save and restart the game after any change.
If a menu needs the D-pad, let the left stick return to center. Hold your left hand beside your left ear
and move the same stick as a D-pad. No Grip needed.
The Player starts in Portuguese on Portuguese Windows systems and in English elsewhere.
Use the language selector at the top to change it. The Player remembers your choice.

READING A CHOICE
In a live scene, this test build can show the whole picture automatically when it detects clipped labels.
If only the D-pad appears, face forward and keep the stick centered. Hold either hand beside the ear
on the same side without Grip. Wait a moment for the flat picture. Raising your hand alone sends no direction.
Once you can read the options, move the stick on that side. Let it return to center and lower your hand.
Your scene view should return a few seconds after the labels disappear. If the text stays hidden, report
the scene mode, which eye was affected and whether turning your head helped. Leave out story details.

Check the ZIP's SHA-256 against SHA256SUMS.txt in the release. The executable and DLL are unsigned.
If the value differs or Windows blocks a file, stop. Leave system protections enabled.

BEFORE YOU START
1. Close the game. Check your Steam account and wait for Steam to finish syncing.
2. The mod uses your regular saves. Please back up the whole folder in a separate, safe location.
   Documents\DEATH STRANDING 2 - ON THE BEACH
3. Check the game version. This package recognizes {version}.
4. On Radeon, start the original game on your monitor and let it create the graphics profile.
   New players should wait for the first save before quitting. The “Open to prepare” button already uses VR.
5. Extract the ZIP outside the game folder. Choose one of the two installation methods.

Optional PowerShell check from the extracted folder
   (Start-Process '.\DS2 VR Player.exe' -ArgumentList '--verify-package' -Wait -PassThru).ExitCode
A result of 0 means the launcher resources are readable and the manual DLL matches the embedded copy.
This does not establish the origin of the package. The check leaves Steam and the game closed.

WITH THE LAUNCHER
1. Open DS2 VR Player.exe. The local page opens in a separate Edge window when available.
   If Edge is missing or cannot start, the launcher uses your default browser. No Python is required.
   If you see the old OFXR notice, click Confirm change before switching languages or playing.
2. Check the game folder. If you see Installed, skip to step 3.
   If you see Previous version, check the build, click Remove and confirm. See UPDATING below.
   If another mod uses version.dll, stop. The Player keeps that file intact.
   Click Install. Stop if the backup fails.
   Watch the file count as the saves are copied and checked. Wait for Installed and the Play now button.
   If a step fails, correct the problem and click Check again to read the current state.
3. Connect the headset, open its app and select its OpenXR runtime in Windows.
4. Disable external frame generation, including OFXR, for the first test. See PICTURE below.
5. Click Play now once. Let shaders finish. Choose Continue with an existing save in an open area.
   You may still notice a brief pause the first time you enter an area after shader preparation.
   If the frame rate stays low, note the location and the FPS readings on a second pass.

The launcher copies and verifies local saves before installation and every time you launch the game with it.
Backups are in %LOCALAPPDATA%\ds2vr\backups. A .partial folder indicates an incomplete copy.
If you move your Windows Documents folder, reopen the launcher.
The backup covers all local profiles. The launcher cannot verify which account will play or check Steam Cloud.
Even with one local profile, check that the backup contains your progress before starting a new game.
If no profile has local progress and there are signs of previous use, the launcher blocks installation and play.
Check your Steam account and sync status. If you had progress, recover your saves before continuing.
If you never had progress, remove the mod if installed. Play on your monitor until the first save.
Let Steam finish syncing before you install the mod.
When local Steam data suggests a first launch, there may be only metadata or nothing to copy.
Play now starts the game through Steam. Progress stays in the game's usual save folder.
If you start directly from Steam, back up your saves yourself, even if you installed the mod with the launcher.
Before confirming a new game that could replace your progress, check that your backup contains your saves.

MANUAL COPY
1. In Steam, choose Manage > Browse local files.
2. If there is already a version.dll, stop. Keep the other mod's file intact.
3. Copy only Manual\version.dll into the folder containing DS2.exe.
4. Before each launch, check your Steam account and sync status and back up the save folder.
5. Set up OpenXR and start the game from Steam. A manual install makes no automatic backups.

ULTRA PERFORMANCE
With the game closed, go to Picture → Ultra Performance to reduce VRAM use.
Player selects it automatically on a supported card with up to 12 GB of detected VRAM if you have no saved profile.
If you already have settings, they stay in place. You can enable this profile on any supported card.
The Economy preset starts at Light (up to 1280 × 1440 per eye), 80% scale, Native Framegen and Low game graphics.
It uses Balanced on GeForce and experimental FSR on Radeon. Playability with 12 GB is still unverified.
In Advanced · in-game VR graphics, set Overall quality → Low for all eight groups.
Click Save settings and try a familiar route. Check how smooth it feels to walk and turn your head.
If comfortable, close the game and raise only Textures and filtering to Medium. Overall quality now shows Custom.
Save, restart and repeat the same route. Raise one group at a time while play feels smooth.
If you notice stuttering or visual glitches, undo the last change, save and test again.
Overall quality sets all groups to Low, Medium or High at once. Your desktop graphics settings stay intact.
Economy resets the VR starting settings and all eight groups. Save to keep the change.
Turning Ultra Performance off keeps your custom levels for later.

INTERMEDIATE
With the game closed, choose Picture → Intermediate. The preset enables Ultra Performance and Native Framegen.
On GeForce it uses Balanced, Detail (up to 1792 × 2016 per eye) and 100% scale. Radeon keeps FSR at 80%.
The target is 30 real pairs/s at 90 Hz with 3× generation. Select 90 Hz in the headset app too.
High · Textures and filtering, terrain and level of detail.
Medium · Clouds and volumetric lighting, reflections and translucency.
Low · Shadows and ambient occlusion (off).
Open Advanced to adjust each group. The mixed levels appear as Custom under Overall quality.
Choose Save settings to confirm or Discard changes to return to your saved values.

PICTURE
Outside Ultra Performance on GeForce, start with Native Framegen, Balanced, 80% and 90 Hz.
Balanced sharpens the center of both eyes.
At 90 Hz with 3× generation, the target is 30 real pairs/s. Check Settings → Frame stats in VR.
Quality sharpens both views edge to edge. Performance is experimental. It draws one eye and reconstructs the other.
If you see glitches on hands, sleeves or leaves in Performance, try Balanced.
Render scale controls the size drawn before upscaling. Each generation mode keeps its own scale.
On GeForce, choose 50% to 100% in steps of five percentage points. Lower scales can soften text and fine details.
Under Picture → Advanced, choose your desired rate and check the target in real pairs per second.
Select the same Hz in your headset app. The mod follows the actual refresh rate reported by OpenXR.
At 72 Hz, the default targets 36 pairs/s at 2×. Economy targets 24 at 3× and may increase latency.
At 80 Hz, the default targets about 26.7 pairs/s at 3×. Economy targets 20 at 4× and may increase latency.
The Economy preset enables both Economy options and suggests 72 Hz. Only the option for the active rate applies.
OpenXR now shows a reading from the running game. Last Player reading refers to the previous session.
The refresh rate in Hz and the rendering scale in percent are separate settings.
If you change Economy in the headset, restart the game to apply it. Check comfort before playing for longer.
The multiplier leaves the picture profile and per-eye resolution unchanged.
The per-eye limit is a ceiling. The launcher shows sizes from the last session when available.
In the headset, under Settings → Frame stats, “Measured · 1 view” shows the input size of the rendered view.
“Estimate” is a calculated size.
On Radeon, the only profile is experimental stereo FSR at a fixed 80% scale and up to 1792 × 2016 per eye.
In FSR tests on a GeForce with a simulated headset, the first-person view paused for about 2.4 seconds
before stereo began. The picture resumed on its own.
Testing on Radeon hardware is still pending.

FPS WHILE PLAYING
In Player, go to Picture → Show FPS in VR. In the headset, use Settings → Frame stats → Show FPS in VR.
The counter is off by default. It follows your head at the top right during first-person play.
Close the panel and wait one second. The counter hides in menus and starts a new reading when you return.
Original counts stereo pairs from the game. Generated counts new frames made by Native Framegen.
Submitted counts stereo frames the mod sent to OpenXR, including repeats. Hz is the reported refresh rate.
The numbers are rounded rates per second measured over the same interval.
For example, 30 | 80 of 90 means 30 original pairs/s and 90 submitted frames/s, including 80 generated frames/s.
Do not add Original and Generated. A newly generated frame can already use the latest original.
With OFXR, Generated shows --. Press F6 to check the external layer's own output.
Peak shows the longest gap OpenXR predicted between new pairs over the last five readings, about five seconds.
A 125 ms peak can reveal a brief hitch after FPS recovers. Repeats leave the gap open until a new pair arrives.
The peak appears after two distinct pairs. Gaps of ten seconds or longer show as 10 s+.

DLSS ON GEFORCE
The Player shows the installed version. DLSS 310.9.16 with the Default preset worked in previous tests.
Newer versions may still be untested. If the image looks stable, keep your current version.
To investigate image problems, close the game and keep the original version before using DLSS Swapper.
Select DS2, change only DLSS Super Resolution and compare the same area. Restore the original if it looks worse.

OPTIONAL CALIBRATION ON GEFORCE
Calibration requires Native Framegen. New profiles use it with Balanced at 80%. You can skip this step.
Wait until you have a save you can continue. Close the game. Calibrate picture on the Home tab starts it again.
Keep the tab open. Choose Continue, close menus and walk slowly along the same quiet stretch in first-person VR.
After 30 seconds of warm-up the Player compares 80% and 100% twice each. The whole check takes about three minutes.
Opening the VR panel during the comparison stops the measurement, even if you only want to see Frame stats.
You can cancel at any time. The game returns to your saved scale when the check ends.
Cancelling the measurement leaves the game running. You can preview settings while Steam finishes launching.
To save changes, wait for the launch to finish and close the game. Use Check again to refresh the status.
Close the game and choose Apply suggestion or Keep current settings. The picture profile stays the same.
An interruption, uncertain readings or a simulator session will leave your settings untouched.

OPTIONAL EXTERNAL FRAME GENERATION
Native without Framegen works on its own. Older integrated OFXR modes now use this mode and keep their scale.
On GeForce or Radeon, close the game. Under Picture, select Native without Framegen. Click Save settings if shown.
If you want OFXR, use the official release at https://github.com/tig3rmast3r/OFXR-Bridge/releases
Extract it outside the game folder. In v0.5.1, start OFXRBridgeTray.exe, choose Enable and enable DS2.exe.
On Radeon, choose OpticalFlow → FidelityFX in OFXR. AMD FSR still upscales the image for both eyes.
We have yet to test this combination on Radeon hardware.
Use normal stereo. Let only OFXR generate frames. Turn off other smoothing, including SSW.
Start the game and check F6 after shaders settle.
Compare the game and output rates. An enabled profile alone cannot confirm generation.
The OFXR layer can load even with the DS2 profile off, which disables Native Framegen.
To return to Native Framegen, close the game, choose Disable in the tray and exit OFXR.
Under Picture, select Native Framegen, save your settings and restart the game.

OPTIONAL PRESETS
Open Comfort to preview Immersive or Comfort. Only differences from your saved settings appear.
Immersive surrounds you with the scene and enables manual reloads with B to release the magazine.
It also lets you throw grenades with a swing and climb ropes and ladders by hand.
Comfort uses windowed scenes, keeps the wrist visible, enables watch vibration and shows tips until learned.
It turns off Ropes and ladders by hand so you can climb with the stick.
Uncheck anything you want to keep, then choose Save selected changes. Cancel preview leaves all settings intact.

CUSTOMIZE CONTROLS
Choose a profile for the controllers you hold. If the system emulates Touch, use Meta Quest.
For Index controllers, including on a Pimax headset, try Valve Index. Press the left trackpad
to open the panel. A light touch on its surface is not enough.

Under Controls, find the action and select a new input of the same type. If another action uses
that input, the two swap. For example, swapping Confirm with Back also swaps Pick up with Cancel.
Stick clicks and movement are independent. Tracking and vibration stay with the physical hand.
Review the swaps, save settings and restart the game. Each profile remembers its own layout.

If something fails, close the game. Under Controls, check which inputs OpenXR reported during your
last session with both controllers. Your system can still reserve a button even after a swap.
Use Undo before saving or Reset profile and Save settings on the PC to recover the default.
Import JSON accepts one DS2 VR control profile at a time. Review it before saving.
Export JSON includes only the selected layout. Keep a copy before experimenting.

MENU BUTTON
In Player, open Home → Headset and controllers → Menu button. Choose Menu on the left controller (default),
left stick click (L3) or right stick click (R3). Save and restart the game.
For a simple layout, "menu_button" in %LOCALAPPDATA%\ds2vr\fit.json is 0 for Menu, 1 for L3 or 2 for R3.
Custom maps take priority over this value. Edit them under Controls.
If your controller doesn't report a stick click, switch back to the default in Player.
The original Menu button takes over the selected click. Tilting either stick still works as before.
If your headset reserves Menu, you lose the old click action and the shortcut to take vehicles apart.
You can still swing both arms to sprint and raise them to jump.

IN THE GAME
VR starts automatically. The steps below use the Quest defaults. See your layout in the Player guide.
The Guide opens in the headset the first time you play. Sit or stand as you will play and look straight ahead.
Point with your right hand and use the right trigger to choose Settings → Recenter.
Wait for Recentered, then press B to close. If you change position or recentering fails, keep both controllers
in view of the headset and reopen the panel to try again.
To adjust your height on foot, open Settings → Comfort → Camera height.
Hold left Grip by your left ear. On foot with empty hands, look at a spot and pull the right trigger
to mark it. One pulse confirms a new marker. Two mean no marker was confirmed.
While walking, tap your chosen Menu button for the VR panel. Hold it for the game's menu.
In the game's menus or while interacting in your room, hold Menu for a second to open the VR panel.
During an active cutscene, the game handles Menu. Wait until the cutscene ends to open the panel.
In menus, either stick can act as the D-pad when held beside the ear on the same side.
Center the stick before raising or lowering your hand. For missing labels in scenes, see READING A CHOICE above.
At a delivery terminal, lower your hand and use the left stick for lists and confirmation dialogs.
The map preview beside the orders stays still. In Final Preparations, tap up from the top row to highlight Exit.
On the interactive map, the left stick pans the view. For D-pad options, raise your left hand to your ear
and use the same stick. Lower your hand to pan again.
At either truck door, wait for the entry prompt. Tap X or reach diagonally forward with the hand
on that side and close it slowly. Keep the other hand open.
On any vehicle, including the board and floating carrier, hold the left Grip by your left ear for the same
compass, distances and markers as on foot. Look at a spot and tap X when marking is available.
The triggers keep their usual functions. Before using X to get off, release Grip or lower your hand
to close the visor.
For the compact compass, turn off Full vehicle visor under Comfort → Advanced → Board and vehicles
in Player or Settings → Comfort in VR.
With the repair spray equipped, the left wrist shows case condition. Compare the same case as you spray it.
A full bar means the case is intact. Cargo contents and the amount left in the can are separate readings.
A dash means no case reading. Putting the spray away hides the bar.
In the Player, choose Comfort, then Snap turn for the angle per push or Smooth turn for the speed.
To climb vertical ropes and ladders with the stick, turn off Ropes and ladders by hand in Comfort.
In VR, find the same switch under Settings → Comfort. Two hands on ledges applies only to pulling up over an edge.
Some game graphics options are limited during VR. The mod keeps the installed version of DLSS.

BALANCE AND CARGO
While walking or running, spread your arms without squeezing anything. You can also hold both straps
at your chest with the Grips. To take the pack off, keep squeezing the Grips as you pull your hands apart.
To fit the gesture, open Settings → Comfort → Arm reach for balance in VR and choose Measure.
Look ahead, release both triggers and Grips and spread your arms to the sides as far as feels comfortable.
Hold for 1 second. A pulse confirms the measurement. The panel shows how far to reach on each side.
You can bend your elbows as you play. Each side engages at 60% of its reach (at least 36 cm) and
holds down to 50% (at least 31 cm). Choose Measure to repeat or Default to return to 45 cm per side.
Cancel keeps your previous measurement.
To collect crystals, wait for the prompt. Even when standing still, reach down and out to one side with an
open hand. Keep your other hand close to your body. Pause and repeat the reach to collect again.
For a shorter reach, stop walking and finish slightly in front of you. Hold still for about a third
of a second. While walking, extend your arm farther out to the side.
To open the cargo list, start with your right hand open and empty in front of you. Move it behind your
waist with fingers pointing back and pause briefly. Choose with the right stick and take the item with
right Grip. Bring your hand forward to close the list.

STOWING A CASE
Hold the case in one hand. Pause just behind that shoulder. One short buzz means the case fits
in your backpack. Release Grip there. Two pulses confirm the case reached the pack.
If you feel no cue, bring the case forward and check for space before trying again.

WRIST WEIGHT
Look at your left wrist for the weight and capacity below the item count. When limits are available,
the wrist shows Caution in yellow in the warning range and Critical in red at capacity or above.
The color uses your load before rounding. When space allows, a plus sign marks the excess in kg.
At the exact limit the warning appears without an excess.

STEERING THE BOARD
Steer with the left stick. To try leaning, open Settings → Experimental → Lean to steer the board
in VR. It starts off. Sit or stand comfortably and face forward for a moment as you get on.
Lean your head and torso together for a gentle turn. Return to center to go straight.
The left stick takes priority. Center both the stick and your body before leaning again.
If you sit down or stand up mid-ride, stop and choose Settings → Recenter in the new position.
On the board, stop or slow down near a case. When the game offers it, lower your open hand to the
side that vibrates and squeeze Grip. You can still use A.

AIMING LONG GUNS
In VR, open Settings → Experimental → Light aim damping. It starts off.
When aiming on foot, it smooths small movements with one hand or both. Large turns stay direct.
Try holding a distant point, then switch targets. Turn it off if fine corrections feel slow.

MANUAL RELOAD
With manual reload on, press B to eject a detachable magazine early. Hold left Grip at your hip and
bring the fresh magazine up under the gun. If the tip catches on the rim, lower it a little and line it up
again. Drawing the magazine back with Grip held keeps it in your hand. Release Grip at the opening.
On the rifle, pull the bolt. The pistol is ready as soon as the magazine is seated.

Under Combat and reloading, turn off Automatic reload and select Physical magazine insertion.
Lift the magazine from below, push it straight into the gun until you feel the click, then open
your hand. On a shotgun the opening is behind the trigger hand. If the magazine catches on the rim,
lower it and try again. Work the bolt on long guns. For assisted insertion, leave the physical option off.

PRIVATE ROOM
In VR, check Settings → Comfort → First person in the room. With this off, the room stays flat.
With it on, close the terminal and the mod panel and give stereo a moment to return. The picture
may stay flat if the game's prompts disappear. Looking at the bed may show both sleep times together.
When the game highlights one action, check the label by the bed or backpack. A single sleep time
may appear above the room interface to leave space for subtitles. If there is no room for the label
or several actions are in focus, follow the game's own prompts.

LADDER PLACEMENT
In VR, open Settings → Experimental → Ladder placement. You can change modes during play.
Immersive (default) keeps the usual hand gestures and trigger controls.
Stabilized uses your right controller and ignores sideways wrist roll.
Head aiming lets you look up without pulling the base toward you. Look at the base before pressing
the left trigger. The dot keeps that angle, up to the horizon. As you turn sideways, the dot
can lead your gaze by up to 10°. Aim close to your starting direction for fine adjustments.
Release and pull again to change the angle.
In the last two modes, hold the left trigger to preview and pull the right trigger to place.
Release the left trigger to cancel. Press X during the preview to switch lengths when available.
Your choice is saved independently of climbing and anchor placement.

ITEM WHEEL AND WEAPONS
On foot, release both Grips and triggers. Look at your left wrist as if checking a watch.
From center, tilt the right stick up for Weapons, down for Tools or right for Actions.
Let the stick return to center. Point with your right hand or tilt the stick. Press right Grip or Y to select.
With the wheel closed, hold left Grip and tap Y to switch weapons. Tap Y alone to draw or holster.
In the headset, open Guide → Wheel tutorial for Skip or Replay. If the tutorial is off, choose
Until learned under Settings → Comfort → Tutorial.

HOLDING THE POD
In How to play, search for "pod" and select View hand position to see where to grab.
Stand still with empty hands. Release both Grips and move your hands to belly button height,
one on each side of the base. Pause there, then squeeze both Grips and hold still for about a second.
Once the pod follows your hands, rock it gently. Release both Grips to put it back.

ALPHA LIMITATIONS
Some scenes cannot pause. You may see clipping as you turn, repeated credits or light moving with your head.
If a leg looks misplaced, recenter and check Camera height. Start at 0 cm.
Water can look darker in one eye even in Balanced. Note the eye and active profile.
For stutter or rain artifacts in Performance, switch back to Balanced.
Stop if uncomfortable. Exit through the game menu and wait for the game to close.

IF SOMETHING GOES WRONG
If the picture stays flat on foot, close the menus and the VR panel. If comfortable, wait 15 seconds.
On Home, choose View diagnosis when an alert appears. Problems shows the reason if known and one check.
The Player distinguishes first startup from a later return and reports when stereo comes back.
This works with detailed recording off. Review the text before using Copy diagnosis for AI.
The button copies a short prompt to the clipboard. You decide whether to paste it into a chat.

Start from the Player with your usual desktop settings. In VR the mod requests a fixed input
size and turns off the game's dynamic resolution, upscaling and frame generation. The game
may still list PICO for antialiasing. Picture reports when stereo started from native input.
When the mod renders both eyes with DLSS or FSR, that method replaces PICO.
Your saved graphics settings for playing outside VR stay intact.

On GeForce with DLSS, leave your VR scale in the Player at the value you want, for example 80%.
The mod checks the graphics request again when the game applies the VR resolution.
Once the game prepares full-size images, the mod uses your chosen scale for DLSS.
If the game keeps its smaller PICO buffers, the mod can still draw both eyes at up to 60% when
their sizes are confirmed. This temporary limit does not change your saved scale.
In VR, Picture shows the temporary PICO limit. Frame stats shows the current render scale.
In the Player, Picture also shows the limit if the last measured frame confirms it.
Choosing 60% yourself does not trigger this notice.
If the picture stays flat and the Player reports a PICO issue without recovery, try Native AA (100%)
in the game without the mod, then restart in VR.
Leave the VR render scale in the Player unchanged.

On Radeon, experimental FSR at 80% requires the game to render at native resolution first.
If the game keeps rendering below native resolution, the picture stays flat. The 60% limit applies only to GeForce.
If Home says “VR stopped (AMD FSR)”, VR cannot resume in that session. Close the game completely
and follow the check in Problems before trying VR again. A brief pause alone does not trigger this alert.

If the Player asks you to check each eye, DLSS had to process both eyes together at least once.
Stop playing if the image is distorted or cut off. The log alone cannot confirm a visible defect.

In the VR panel, choose Settings → Report → Mark problem now.
The mod keeps short logs for the last five sessions. Detailed recording is off by default.
In the VR panel, under Detailed recording, choose This session or Always.
To stop during play, press - until you see Off. From Always, the first press takes you to This session.
Wait for Saving... to finish before pressing again or leaving.
With the game closed, open Problems in the launcher and choose Next session, Every session or Off.
Next session applies once, even when you calibrate or prepare shaders.
The launcher returns to Off when the game accepts the request.
The VR panel shows recording status for the current session under Settings → Report.
Each recorded session uses files of up to 200 MB in %LOCALAPPDATA%\ds2vr.
If the next entry would exceed that limit, the mod opens a new file and keeps recording.
Earlier files stay on your PC until you delete them. They contain hand movements.
Save the report before you start the game again. It includes just one part of the session recording.
If the mod can verify the last mark, it uses the part with that mark. Otherwise it uses the latest part.
In Problems, describe what happened without names or account details and save the ZIP to your desktop.
If your desktop is on a network, uses links or sits inside game, save or backup folders, use the VR panel.
From the VR panel, the ZIP goes to %LOCALAPPDATA%\ds2vr alongside ds2vr.log.
Read relatorio.txt before sharing. The mod never uploads the ZIP.
Windows may copy the file to the cloud if your desktop is synced.
Report the issue in English at https://github.com/petonexus/ds2-vr/issues or reply to your test invitation.
Include the build, GPU, VRAM, driver, headset, Hz, profile, scale and real pairs/s. Avoid spoilers.
Keep ZIPs out of public posts. If needed, share only the reviewed file in private.
The ds2vr folder may contain game saves and crash data.
The ZIP excludes images and saves. Hand positions and fault registers require your consent in the launcher.

REMOVAL
Exit from the game menu. Wait until the game and VR have closed. If either stays open, note how long you waited.
In this Player, check the game folder and the installed build. Click Remove and confirm.
This removes only the verified version.dll. It also works with recognized earlier builds, including Alpha 1.
Check the regular game and your progress through Steam. Removing the mod does not restore older saves.
Without the launcher, check version.dll against the SHA-256 in the installed version's guide. If it differs, stop.
If it matches, remove only that version.dll from the game folder.
Keep %LOCALAPPDATA%\ds2vr. It contains your save backups, settings and logs.

RETURNING TO ALPHA 2.4
Close the game, VR and both Players. If %LOCALAPPDATA%\ds2vr\fit.json exists, keep a copy.
Use the Alpha 4 Player to remove Alpha 4, then close it. Open the Alpha 2.4 Player and choose Install.
Saving settings in 2.4 can drop your arm measurements, aim damping, lean steering, Menu button choice
and the option to keep controller compatibility off. To recover your settings after reinstalling Alpha 4,
close the game and Player, keep a copy of the current file and restore only the Alpha 4 fit.json.

SWITCHING VERSIONS
To use the Dev launcher, close the game and click Remove in a Player that recognizes the installed build.
To return to the Player, end the Dev session and wait for cleanup before installing. Keep your settings.

UPDATING
This Player recognizes Alpha 2 (dbcf53d), 2.1 (cc4c1e4), 2.2 (28da782), 2.3 (ee74ae8),
the Alpha 2 preview (35e6e73), the Alpha 2.4 candidate (e9c15dd), Alpha 2.4 (4ba4ac5) and Alpha 2.5 (a565ff7).
It also recognizes the local Alpha 3 candidate (d513745), stereo test (4d1b8f7), PICO diagnosis (67583c4),
PICO recovery (1cfdf72) and arm calibration (36355c6).
Alpha 2.6 (9d2d83c) · Alpha 3 (e7e9974) · Alpha 3.1 (1de5609) · The controls preview (2a88867).
Close the game and VR. Extract the new ZIP to a separate folder outside the game and open the new Player.
If it shows Previous version, check the build and folder. Click Remove and confirm, then click Install.
The new Player checks the size and SHA-256 again before removal. This also covers recognized manual installs.
You can stop after removal. The Player keeps your saves, backups and settings file.
Alpha 2.4/2.5/2.6 only recorded VR Controller Compatibility when it was on. Alpha 4 turns it on by default
if that setting is missing. To keep it off, go to Home → Headset and controllers before playing,
uncheck the option and click Save settings.
If it shows Another DLL, stop. Leave the file in place and check which mod or build installed it.
You can use the original Player if your build is missing from the list. Never overwrite an unknown DLL.

UNSIGNED FILES   |   SHA-256
DS2 VR Player.exe
{launcher_sha256}
Manual\version.dll
{sha256}

An independent fan project. Check the game's terms of use. Use at your own risk.
GPL-3.0 code in LICENSE.txt, without warranty. See THIRD_PARTY.md and NOTICES.txt for credits and licences.
The package contains no game files.
