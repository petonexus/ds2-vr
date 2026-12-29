import sys

sys.path.insert(0, "tools")
from cargo_hands import cargo, from_the_back, open_hand  # noqa: E402
from vehicle_hands import before_him, count, first_that_fits, get_out, moved, reach, seat, seen, to_the_bed  # noqa: E402


def trial(stage):
    """An opened hand leaves a box on the bed of the parked truck, a closed one takes a box of its list off again, and every piece is counted on the way. Scene vehicle, with cargo on the back."""
    stage.context["restore_private_scene"] = True  # boxes change places
    try:
        cab = seat(stage)
        get_out(stage)
        stage.ask("set", "cargo.vehicle", "2")
        yaw = to_the_bed(stage, cab)  # only reads: it ends here when the mod finds no truck
        from_the_back(stage)
        held = count(stage)
        stage.note(held=held)
        if not seen(stage)["beside"]["fits_right"]:
            stage.unknown("the game has no room on the truck for the piece from his back")
        reach(stage, yaw)
        stage.expect(seen(stage)["right"]["loads"], "at the bed the hand feels that opening it loads the box")
        stage.look("over-the-bed")
        open_hand(stage)
        loaded = count(stage)
        stage.note(loaded=loaded)
        stage.expect(moved(held, loaded) == {held["right"][0]: ("right", "vehicle")}, f"that box is on the truck, and no other moved: {moved(held, loaded)}")
        stage.sim("grip r 1")
        stage.pause(1.5)
        stage.sim("grip r 0")
        stage.pause(1.5)
        stage.expect(cargo(stage)["held"]["action"] == 1 and not moved(loaded, count(stage)), "a grip right after it neither gets him in nor moves a box")
        before_him(stage, yaw, far=0)  # away from the bed: only a hand that comes to it empty asks for the list
        reach(stage, yaw)
        listed, lit = first_that_fits(stage)
        stage.expect(listed == loaded["vehicle"], f"the list shows what is on the truck: {len(listed)} of {len(loaded['vehicle'])}")
        stage.sim("grip r 1")
        stage.pause(2)
        taken = count(stage)
        stage.note(taken=taken, mod={key: seen(stage)[key] for key in ("off", "loaded", "unloaded")})
        stage.look("off-the-truck")
        stage.expect(moved(loaded, taken) == {lit: ("vehicle", "right")}, f"the lit box is in his hand, and no other moved: {moved(loaded, taken)}")
    finally:
        stage.ask("path", "stop")
