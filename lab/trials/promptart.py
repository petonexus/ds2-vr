from prompt_art_trial import interface, kinds

# core::ControlArt of the three prompts beside a free piece: A with the open hand, the left grip and the right grip. The same in
# S002/005 and S003/004. Which button has which picture is held by tests/unit/ds2/prompt_choice_tests.cpp.
BESIDE = {5, 15, 16}


def trial(stage):
    """Beside free cargo the game's three prompts show our own pictures, each its own, and the game's without them. Scene slope-2."""
    status = lambda: stage.ask("vr", "status")
    pictures = lambda: status()["prompt_icons"]["pictures"]
    stage.until("both eyes", lambda: status()["state"] == "eyes", 30)
    stage.expect(pictures()["known"], "the five functions that make a picture are where the hook map has them")
    stage.sim("input clear")
    stage.pause(1)
    near = stage.ask("arms")["cargo"]["right"]["nearest"]
    if near is None or near > 2:  # a piece from the back onto the ground
        stage.ask("arms", "drop")
        stage.pause(2)
        stage.sim("grip r 1")
        stage.pause(2)
        stage.sim("input clear")
        stage.pause(2)
    stage.until("a prompt on the screen", lambda: status()["prompt"] == "text", 5)
    amber = {}
    try:
        for name, own in (("game", 0), ("ours", 1), ("back", 0)):
            stage.ask("set", "prompts.own", str(own))
            stage.pause(.8)
            amber[name] = interface(stage, f"interface-{name}")
            stage.picture(f"prompt-{name}", full=True)
    finally:
        stage.ask("set", "prompts.own", "1")
    made = pictures()
    shown = kinds(stage.folder / "interface-game.png", stage.folder / "interface-ours.png")
    stage.note(amber=amber, kinds=shown, pictures=made, icons=status()["prompt_icons"], faults=status().get("faults"))
    stage.expect(made["made"] > 0 and not made["failed"], "the game made pictures from our pixels")
    stage.expect(amber["ours"] > amber["game"] + 60, "ours stand in the interface that the game draws")
    asked = set(made["tapped"]) | set(made["held"])
    stage.expect(BESIDE <= asked, f"the pictures of A, L and R were asked for: {sorted(asked)}")
    stage.expect(shown == len(BESIDE), f"each control has its own picture, not one for two: {shown} kinds")  # not `made`: that counts since the mod began
    stage.expect(amber["back"] < amber["game"] + 60, "and the game's own are back with the switch off")
    stage.expect(made["slowest_us"] < 8000, "none of them took longer than a frame to make")
