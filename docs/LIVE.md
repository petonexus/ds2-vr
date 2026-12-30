# Controls

[Documentation](README.md) · [Item wheel](#item-wheel-and-weapons) · [Scene choices](#reading-a-choice) · [FPS in VR](#fps-in-vr) · [Control table](#control-table) · [Editing the guide](#editing-the-guide)

On foot, tap **Menu** to open the VR panel. Hold it to open the game's menu.
While in a game menu, hold **Menu** for about a second to open the VR panel.
Find illustrated gestures under **Controls** in VR or **How to play** in the Player launcher.

## Customize the controllers

Open **Controls** in Player. Pick the controllers you hold. **Meta Quest** is the
default for Touch and controllers that emulate it. **Valve Index** is experimental and uses a firm press on
the left trackpad for Menu. If your runtime supplies Touch instead, try the Meta Quest profile.

Choose the action first, then its input. Assigning a busy input swaps the two functions. Buttons, analog
pressures and stick movements have separate lists. You can change a stick click without changing its movement.
Tracking and vibration stay on their original sides. The control table below describes the Quest defaults.

Use **Undo** to try another layout. Save settings and restart the game. Player remembers each profile.
If the panel, Confirm or Back stops responding, close the game and return to **Controls** on the PC.
Player shows which inputs OpenXR made available in the last session with both controllers. A suggested
swap uses a free button when possible. Check the affected actions before saving. **Reset profile** restores
the selected defaults. An available input still needs a physical press test.

**Export JSON** writes the current layout only. **Import JSON** previews a DS2 VR controls file before you
save. A custom layout in `fit.json` overrides the older `menu_button` shortcut.

## Change the Menu button

For the Quest defaults, open **Home → Headset and controllers → Menu button**. Choose the left controller's **Menu** button
(default), the left stick click (**L3**) or the right stick click (**R3**). Save and restart the game.
Player stores this choice as `menu_button` in `%LOCALAPPDATA%\ds2vr\fit.json` (`0`, `1` or `2`, respectively).
If your OpenXR runtime doesn't report the chosen click, restore the default in Player.

Choosing a stick swaps its click with the original Menu button. Tilting the stick still works as before.
For example, if you choose R3, press the original Menu button to jump. Hold that button and L3 together to
take a vehicle apart. If your headset reserves the original Menu button, you lose the selected stick's old
click action and the two-button vehicle shortcut. You can still swing both arms to sprint and raise them to jump.

## Item wheel and weapons

On foot, use your **left wrist** for the radial menu. Raising your right hand to your ear activates the scanner and D-pad.

1. Release both Grips and triggers. Look at your left wrist as if checking a watch.
2. Start with the **right stick** centered. Tilt it **up** for Weapons, **down** for Tools or **right** for Actions.
3. When the wheel opens, let the stick return to center. Keep looking at your wrist. Point with your right hand or tilt the right stick toward an item.
4. Once the item lights up, squeeze **right Grip** or tap **Y**. Lower your wrist to cancel.

If pushing right turns a wrist page, open Weapons and tap **A** with the stick centered to cycle tabs.
Use **X** to turn pages with nothing highlighted. In Tools, **X** on a highlighted item puts the packed item in your right hand.

For a quick weapon change, hold **left Grip** and tap **Y**. Tap **Y** alone to draw or holster.
In the headset, look at the bottom of **Guide** for **Wheel tutorial** and choose **Skip** or **Replay**.
If the tutorial is off, choose **Until learned** under **Settings → Comfort → Tutorial**.

## Menus and the D-pad

At the main menu, close the VR Guide with **B** if it is open. Keep your left hand down, move the left stick
up or down to highlight an option and press **A** on the right controller to confirm.
**VR Controller Compatibility** is on by default. If the menu still won't respond, check that it's on
in Player under **Home → Headset and controllers**. If another device stops responding, try disabling compatibility.
Save your settings and restart the game after changing this option.

The left stick also moves through lists and pans the interactive map.
If a menu calls for the D-pad, try this sequence.

1. Let the left stick return to center.
2. Hold your left hand beside your left ear. Leave Grip released.
3. Move the left stick to send a direction. Center it again before lowering your hand.

You can also use your right hand, right ear and right stick in menus.
On foot, the left stick still moves you. Hold the left Grip by your left ear to show the compass.
With empty hands, look at a spot and pull the right trigger to mark it. One pulse confirms a new
marker. Two mean no new marker was confirmed.

On a ride, including the board and floating carrier, the same gesture shows the compass, distances and markers.
Look at a spot and tap **X** when marking is available. Release Grip or lower your hand to close the visor.
For the compact heading and destination, turn off **Full vehicle visor** in **Settings → Comfort**.

## Reading a choice

**If a real-time scene shows only the D-pad icon, wait until you can read the choices.**
In Alpha 2, the mod can show a flat view of the whole scene when it detects cropped text.
To request that view, face forward, center the stick and hold either hand beside the ear on that side without Grip.
Once the text is visible, move that stick to select a direction. Center it again and lower your hand.
The previous view should return a few seconds after the choices disappear. This still needs headset testing.

Alpha 1 only changes the input. Check the guide in your [Player package](https://github.com/petonexus/ds2-vr-releases/releases).
If text stays hidden, [report](https://github.com/petonexus/ds2-vr/issues/new?template=bug_report.md) the build,
scene mode, affected eye and whether facing forward helped. Leave out story details and screenshots.

## FPS in VR

Alpha 2 starts with the counter off. Enable **Picture → Show FPS in VR** in Player or
**Settings → Frame stats → Show FPS in VR** in the headset. In the Dev panel, look under **Picture and text**.
Close the panel and wait about a second. The counter appears at the top right during first-person play.
It hides in menus and starts a fresh reading when you return.

| Reading | Session field | What it counts per second |
| --- | --- | --- |
| Original | `fps_original` | Stereo pairs from the game |
| Generated | `fps_generated` | New Native Framegen images submitted |
| Submitted | `fps_submitted` | Successful stereo submissions to OpenXR, including repeats |

These rates overlap. Use **Submitted** to check delivery to OpenXR. The runtime may display a different rate.
An unavailable reading is `null` in status and `--` on screen. With OFXR, press F6 to check external frame generation.

## Control table

The table uses Touch button names. Grip is the side button under your middle finger.
This table shows the default buttons. Rows marked **Situation** start a new group of controls.

The map wheel in the **In a menu** column opens on the interactive terminal map.
The route map also lets you pan, but does not open the map wheel.

To climb with the stick, turn off **Ropes and ladders by hand** under **Settings → Comfort** in VR.
**Two hands on ledges** applies to pulling yourself over an edge.

**Settings → Experimental → Ladder placement** starts in **Immersive**. The gestures in the table apply to that mode.
**Stabilized** keeps the right controller's direction and removes wrist roll.
With **Head aiming**, look at the base before pulling the left trigger. The dot keeps that elevation,
at most level, while you look up or turn sideways. For more reach, the dot leads moderate turns
by up to 10°. Small corrections near the initial direction and turns of 60° or more stay one-to-one.
Release and pull again to choose a new angle.
In either alternative, hold the left trigger for a preview, tap X to switch lengths when available, then pull the right trigger to place or release the left to cancel.

At either truck door, wait for the entry prompt. Extend an open hand forward or diagonally
towards the door on the same side, then close it slowly. Keep the other hand open. You can also tap X.

**Settings → Experimental → Light aim damping** smooths small rotations when aiming a long gun on foot.
It starts off. Try it with one hand and with the support grip. Large turns and reload gestures stay direct.

**Settings → Experimental → Lean to steer the board** starts off. Face forward in a comfortable
seated or standing position when you mount the board. Lean your head and torso together to turn.
Return to center to go straight. The left stick overrides leaning. Center the stick and your
body before leaning into the next turn. If you sit down or stand up mid-ride, stop and recenter.

To stow a case, pause with it in one hand just behind that shoulder. A short pulse means it
fits in your backpack. Release Grip there. Two pulses confirm the case reached the pack.

The reload gesture applies to manual reloads. If the magazine behaves differently, open
**Comfort → Advanced → Combat and reloading** in Player and check **Automatic reload** and **Eject only with B**.
To require a full insertion, turn off **Automatic reload** and select **Physical magazine insertion**.
Push straight up from below until the stop clicks. You can release at the click. If the tip catches,
lower it to the rim and line it up again. With this setting off, the existing release assist still works.

<!-- CMake reads the following table. Keep the markers, header and column order intact. -->

<!-- controls -->
| Control | In the world | In a menu |
|---|---|---|
| On foot | Situation | Nothing |
| Left stick | Walks where you look. Click to sprint or swing both arms | Main menu, lists and map. For the D-pad, center it and use it by your left ear |
| Right stick | Turns you left or right. Click to jump. Push down or lower your head to crouch | Same as the right stick on a gamepad |
| Right A | Pick up, collect or hand over an item | A |
| Crystals | When prompted, reach down and out to the side with an open hand. Pause briefly. Reach again or walk with your hand out | Nothing |
| Left X | Talk, interact, ride or rest. Follow the on-screen prompt to tap or hold | X |
| Door, vehicle or terminal | When X appears, reach out and slowly close one hand. Keep the other hand open | Nothing |
| Like a structure or cargo | Near another player's item, hold Grip with your thumb off the buttons and give a thumbs-up. A small icon confirms the Like | Nothing |
| Left ear | Raise your left hand and hold its Grip for the compass. With empty hands, mark with the right trigger. The left stick still walks | Left stick acts as the D-pad. On the map, press left to open the wheel |
| Right ear | Raise your right hand to use the scanner. Keep it there to use the right stick as arrows while the left stick moves you | Right stick acts as the D-pad. No Grip needed |
| Left wrist | Release both Grips and triggers. Look at your left wrist. From center, tilt the right stick up for Weapons, down for Tools or right for Actions | On the map, look at your wrist and push the left stick left to open the wheel |
| Wheel of items | Center the right stick again. Point with your right hand or tilt the stick. Press right Grip or Y. A changes tabs. X turns pages or takes a highlighted tool in its case | Nothing |
| Jump with the body | Raise both arms above your head, even while running or holding a gun without aiming. As you land, your view stays up and only your hands are visible | Nothing |
| Ladder or anchor | Hold the left trigger to aim and pull the right to place. A downward strike works with anchors and immersive ladders. Ladder modes are in Settings → Experimental | Nothing |
| Length of a ladder | Press X during preview to change length when available. In Immersive, spread both closed hands to extend or bring them together to shorten | Nothing |
| Ladder in both hands | In Immersive, hold both Grips to preview. Line up one hand ahead of the other to aim. Release both Grips to place the ladder | Nothing |
| Left hand on a ladder | In Immersive, grip the ladder with your left hand to preview. Aim with your right hand and release the left Grip to place it | Nothing |
| Backpack | Grab both straps, spread your arms and hold them out to remove the backpack. You can also hold Y to take it off or put it back on | Nothing |
| Pod on the chest | With Grips released, reach for the base at belly button height. Squeeze both Grips and hold still for 1 s. Rock gently once the pod follows. Release both to put it back. | Nothing |
| Hold the breath | Close an empty hand in front of your mouth. Open it to breathe again | Nothing |
| Look far | Select this under Actions on the wheel and look around. The right trigger marks the center of your view. Any other button closes it | Nothing |
| Watch buzzes | One light pulse on your left hand signals a message or call. Three strong pulses warn of danger. You can disable these alerts in the panel | Nothing |
| Photo | Choose Photo under Actions on the wheel. As the timer counts down from 3, lower your arm and frame the shot. The photo appears on your left wrist | Nothing |
| Drink from the canteen | Hold the left Grip and bring that hand to your mouth twice. A pulse confirms the first motion. Or choose the canteen under Tools and raise either hand to your mouth | Nothing |
| Gun | Situation | Nothing |
| Left Y | Tap to draw or holster your weapon. Hold left Grip and tap Y to switch to the next weapon | Y |
| Triggers | Hold the left trigger or right Grip to aim. On a sniper rifle, this opens the scope. Pull the right trigger to fire | Same as the triggers on an Xbox controller |
| Reload | Press B to eject early. Hold left Grip at your hip, bring the magazine under the gun and open the hand. Pull the bolt on the rifle. The pistol is ready | Nothing |
| Left hand on the gun | Grip the front of the gun with your left hand to steady it and adjust the barrel height | Nothing |
| Gun away | Move your right hand to your hip and press right Grip once | Nothing |
| Spray | Hold right Grip and pull the right trigger. Aim at your torso, backpack or a case in your other hand to repair a container. Aim forward for other uses | Nothing |
| Grenade | Hold right Grip to aim and pull the right trigger to throw. With Immersive grenades on, hold right Grip, swing and release it mid-swing | Nothing |
| Fight | Situation | Nothing |
| Punch | Squeeze Grip and trigger together and punch forward. The hit lands where your fist connects | Nothing |
| Blow with a crate | Swing the crate quickly at an enemy in front of you. The crate leaves your hand on impact | Nothing |
| Guard | Hold both fists close together in front of your mouth or face | Nothing |
| Dodge | While guarding, move your head quickly to either side | Nothing |
| Losing your balance | Walk or run with arms spread and hands open, or grip both straps. If one hand vibrates harder, grab the opposite strap. Adjust in Arm reach for balance | Nothing |
| Break free | If something grabs you, shake your hands back and forth or press B repeatedly | Nothing |
| Right B | Cancel. To punch with B, enable Punch on B too | B |
| Cargo | Situation | Nothing |
| One grip | Grab a handle or edge. Release to drop, behind your shoulder to stow, against the opposite upper arm to leave cargo or mid-swing to throw | Same-side shoulder button. On the map, hold Grip and move your hand to pan |
| Both grips | Carry large cargo with both hands. Release one Grip to keep it in the other hand. Each hand vibrates once when it catches a backpack strap | Both shoulder buttons. On the map, spread hands to zoom in, pinch to zoom out |
| Catch a piece | Close an empty hand around cargo in midair | Nothing |
| Cargo list | Move your empty, open right hand behind your waist, fingers pointing back. Pause. Select with the right stick, grab with right Grip and bring your hand forward to close | Nothing |
| Arrange the load | With the list open, push your open hand up under the pack or choose the last entry. The list tells you if the load was already organized | Nothing |
| Gun from the cargo | Hold the packed weapon in your right hand and tap it with your open left hand to equip it. Press Y to holster it | Nothing |
| Box in the hand | Hold the case still near your face and look at it to check its weight, condition and handling instructions | Nothing |
| Vehicle | Situation | Nothing |
| Vehicle visor | Hold left Grip by your left ear for distances and markers. Look at a spot and tap X when available. Turn off Full vehicle visor in Comfort for the compact compass | Nothing |
| Pedals | The right trigger accelerates. The left trigger brakes and reverses | Nothing |
| Motorcycle handlebar | Grip one or both handlebars and turn to steer. You can also use the left stick | Nothing |
| Truck lever | Use your right hand to grip the lever in front of your thigh. Move it sideways to steer or use the left stick | Nothing |
| Coffin board | Steer with the left stick or lean (Experimental). Crouch while accelerating to boost. To jump, bend your knees and rise with both arms or click the right stick | Nothing |
| Cargo on the board | When cargo is offered, slow down. Lower your open hand on the side that vibrates. Squeeze that Grip or press A | Nothing |
| Take a vehicle apart | Stand beside the vehicle, press both sticks and hold them down | Nothing |
| Climbing | Situation | Nothing |
| Edge of a rock or a wall | Grip the edge and pull it down. Weapons stow automatically. Enable Two hands on ledges to require both hands | Nothing |
| Top of a ladder, rock ahead | Look at the rock, grab the top rung with both hands and pull down to jump onto it | Nothing |
| Climbing rope | Grip higher and pull it down to climb. Grip lower and push up to descend. With Ropes and ladders by hand enabled, the left stick only moves you down the rope | Nothing |
| Menus | Situation | Nothing |
| Menu button, short press | Toggle this panel. At an interaction point in your private room, open the terminal. During cutscenes, open the game's menu | Close the game's menu (Start) |
| Menu button, held about 1 s | Open the game's menu (Start). At an interaction point in your private room, open this panel | Open this panel |
| Finger on the left wrist | Look at your left wrist and touch it with a finger of your open right hand. This opens the game menu on foot or in a vehicle, or the terminal in your private room | Each touch presses View once |
<!-- /controls -->

## Editing the guide

[CMake](../cmake/controls.cmake) turns the marked table into the English control guide for the VR panel and Player.
Keep the markers, headers and column order intact. Use plain text in each cell. The first column also identifies
the [illustrations](../src/core/control_pictures.cpp) and [Brazilian Portuguese text](../src/ds2/panel_copy.cpp).

Trace a change to its input rule and check both languages. For example, the [ear gesture](../src/core/ear_pad.cpp)
has [tests for returning the stick to center](../tests/unit/core/ear_pad_tests.cpp).
The [control table tests](../tests/unit/core/controls_tests.cpp) check row names, text length and illustrations.
When an instruction changes, check the [English](player/README.txt) and [Portuguese](player/LEIA-ME.txt)
guides in the Player package as well.
