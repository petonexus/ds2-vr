# Controls

Use the left stick first in game menus. If a menu ignores it, let the stick return to center.
Keep your left hand beside your left ear and move the same stick again. It now acts as the D-pad.
The right hand and stick work the same way beside your right ear. You do not need to squeeze Grip.

If only the D-pad icon appears in a real-time scene, face forward and hold either hand beside the ear on that side.
Keep the stick centered and leave Grip released. In this test build the scene can switch to a flat picture
automatically or after a short hold. Wait until you can read the choices before moving the stick.
Center it again and lower your hand. The previous view should return a few seconds after the options disappear.
If text stays hidden, report the build, scene mode and viewing direction without story details.

Tap Menu on the left controller while walking to open the VR panel. Open **Controls** for illustrated gestures.
In Player, use **Settings → Comfort** for **Ropes and ladders by hand** and **Two hands on ledges**.
Turn off the first to climb with the stick. The second changes the grip required on an edge.

Choose **Settings → Frame stats → Show FPS in VR** in the Player headset panel or **Picture → Show FPS in VR**
in the launcher. In the Dev panel the switch is under **Picture and text**. Close the panel to see the counter at the top right.
It samples during first-person play and resets when hidden. The first reading takes one second.
In session status, `fps_original` counts game pairs per second, `fps_generated` counts fresh Native Framegen
images submitted per second and `fps_submitted` includes every successful stereo submission, even repeats.
These rates overlap. Use `fps_submitted` to check delivery to OpenXR. The runtime may display a different rate.
An unavailable reading is `null` in status and `--` on screen. For OFXR generation, check F6.

The table below uses Touch button names. Grip is the side button under your middle finger.

<!-- CMake reads the following table. Keep the markers, header and column order intact. -->

<!-- controls -->
| Control | In the world | In a menu |
|---|---|---|
| On foot | Situation | Nothing |
| Left stick | Walks where you look. Click to sprint or swing both arms | Lists and map. If stuck, center the stick and use it by your left ear as a D-pad |
| Right stick | Turns you left or right. Click to jump. Push down or lower your head to crouch | Same as the right stick on a gamepad |
| Right A | Pick up, collect or hand over an item | A |
| Crystals | Keep walking with one hand open, low and out to the side | Nothing |
| Left X | Talk, interact, ride or rest. Follow the on-screen prompt to tap or hold | X |
| Door, vehicle or terminal | When X appears, reach out and slowly close one hand. Keep the other hand open | Nothing |
| Like a structure or cargo | Near another player's item, hold Grip with your thumb off the buttons and give a thumbs-up. A small icon confirms the Like | Nothing |
| Left ear | Raise your left hand and hold its Grip to show the compass and markers. Release or lower your hand to hide them. The left stick still walks | Left stick acts as the D-pad. On the map, press left to open the wheel |
| Right ear | Raise your right hand to use the scanner. Keep it there to use the right stick as arrows while the left stick moves you | Right stick acts as the D-pad. No Grip needed |
| Left wrist | Look at your wrist for health, objective and cargo. Right stick up opens weapons, down tools and right actions. A changes tabs, X turns pages and Y selects | On the map, look at your wrist and push the left stick left to open the wheel |
| Jump with the body | Raise both arms above your head, even while running or holding a gun without aiming. As you land, your view stays up and only your hands are visible | Nothing |
| Wheel of items | Point with your right hand or use the right stick. Press right Grip or Y to select. In Tools, press X to put the packed item in your right hand | Nothing |
| Ladder or anchor | Hold the left trigger to aim. Move your hand sharply down or pull the right trigger to place the item | Nothing |
| Length of a ladder | With the ladder out, close both hands. Spread them apart to extend the ladder or bring them together to shorten it | Nothing |
| Ladder in both hands | Hold both Grips without touching the triggers to preview. Line up one hand ahead of the other to aim. Release both Grips to place the ladder | Nothing |
| Left hand on a ladder | Hold the ladder with your left hand to preview. Aim with your right hand and release your left Grip to place it | Nothing |
| Backpack | Grab both straps, spread your arms and hold them out to remove the backpack. You can also hold Y to take it off or put it back on | Nothing |
| Pod on the chest | Close both hands around the base of the pod. Wait until it follows your hands, then rock it gently. Open both hands to put it back | Nothing |
| Hold the breath | Close an empty hand in front of your mouth. Open it to breathe again | Nothing |
| Look far | Select this under Actions on the wheel and look around. The right trigger marks the center of your view. Any other button closes it | Nothing |
| Watch buzzes | One light pulse on your left hand signals a message or call. Three strong pulses warn of danger. You can disable these alerts in the panel | Nothing |
| Photo | Choose Photo under Actions on the wheel. As the timer counts down from 3, lower your arm and frame the shot. The photo appears on your left wrist | Nothing |
| Drink from the canteen | Hold the left Grip and bring that hand to your mouth twice. A pulse confirms the first motion. Or choose the canteen under Tools and raise either hand to your mouth | Nothing |
| Gun | Situation | Nothing |
| Left Y | Tap to draw or holster your weapon. Hold left Grip and tap Y to switch to the next weapon | Y |
| Triggers | Hold the left trigger or right Grip to aim. On a sniper rifle, this opens the scope. Pull the right trigger to fire | Same as the triggers on an Xbox controller |
| Reload | Press B to eject early. Hold left Grip at your hip for a new magazine. Move it under the gun, open the hand and pull the bolt | Nothing |
| Left hand on the gun | Grip the front of the gun with your left hand to steady it and adjust the barrel height | Nothing |
| Gun away | Move your right hand to your hip and press right Grip once | Nothing |
| Spray | Hold right Grip and pull the right trigger. Aim at your torso, backpack or a case in your other hand to repair a container. Aim forward for other uses | Nothing |
| Grenade | Hold right Grip to aim and pull the right trigger to throw. With Immersive grenades on, hold right Grip, swing and release it mid-swing | Nothing |
| Fight | Situation | Nothing |
| Punch | Squeeze Grip and trigger together and punch forward. The hit lands where your fist connects | Nothing |
| Blow with a crate | Swing the crate quickly at an enemy in front of you. The crate leaves your hand on impact | Nothing |
| Guard | Hold both fists close together in front of your mouth or face | Nothing |
| Dodge | While guarding, move your head quickly to either side | Nothing |
| Losing your balance | The hand on the side pulling you off balance vibrates harder. Grab the opposite strap, hold both straps or spread your arms | Nothing |
| Break free | If something grabs you, shake your hands back and forth or press B repeatedly | Nothing |
| Right B | Cancel. To punch with B, enable Punch on B too | B |
| Cargo | Situation | Nothing |
| One grip | Grab a handle or edge. Release to drop, behind your shoulder to stow, against the opposite upper arm to leave cargo or mid-swing to throw | Same-side shoulder button. On the map, hold Grip and move your hand to pan |
| Both grips | Carry large cargo with both hands. Release one Grip to keep it in the other hand. With empty hands, grip both backpack straps for balance | Both shoulder buttons. On the map, spread hands to zoom in, pinch to zoom out |
| Catch a piece | Close an empty hand around cargo in midair | Nothing |
| Cargo list | Hold your open right hand low behind your back, fingers pointing back. Select with the right stick and grab with right Grip. Bring your hand forward to close | Nothing |
| Arrange the load | With the list open, push your open hand up under the pack or choose the last entry. The list tells you if the load was already organized | Nothing |
| Gun from the cargo | Hold the packed weapon in your right hand and tap it with your open left hand to equip it. Press Y to holster it | Nothing |
| Box in the hand | Hold the case still near your face and look at it to check its weight, condition and handling instructions | Nothing |
| Vehicle | Situation | Nothing |
| Pedals | The right trigger accelerates. The left trigger brakes and reverses | Nothing |
| Motorcycle handlebar | Grip one or both handlebars and turn to steer. You can also use the left stick | Nothing |
| Truck lever | Use your right hand to grip the lever in front of your thigh. Move it sideways to steer or use the left stick | Nothing |
| Coffin board | Crouch while accelerating to boost. To jump, bend your knees and rise with both arms, or click the right stick | Nothing |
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
