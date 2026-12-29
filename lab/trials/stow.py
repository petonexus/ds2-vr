def left(stage):
    now = stage.ask("arms")
    if not (now.get("cargo") or {}).get("ready"):
        stage.broken("not on foot, or the game's hands are not as this build has them")
    hand = {**(cargo := now["cargo"]["left"]), "nearest": 9 if cargo["nearest"] is None else cargo["nearest"]}  # none if none is free
    return hand, now["held"]["cargo_left"]


def press(stage, *lines):
    for line in lines:
        stage.sim(line)
        stage.pause(2)
    return left(stage)


def carry(stage, at):
    stage.hands(left=(*at, 0, 0, 0))
    stage.pause(1)
    return left(stage)[0]


def trial(stage):
    """A left hand closed at a free piece takes it, and a hand opened behind its shoulder stows the piece on the back instead of putting it down.
    On foot, with cargo."""
    stage.ask("arms", "drop")  # the back gets a free place for the stow, and the right hand puts the piece down for the left one
    hand, held = press(stage, "grip r 1", "input clear")
    if held or hand["nearest"] > 2:
        stage.broken(f"no free piece within a step, and none came off the back ({hand})")
    piece = hand["nearest_at"]
    at = [piece["x"], piece["z"], -piece["y"]]  # the simulator's x right, y up, z back
    for _ in range(2):  # where the piece should be, then by what the controller missed: the arm need not reach it
        palm = (hand := carry(stage, at))["palm"] or piece
        at = [at[0] + piece["x"] - palm["x"], at[1] + piece["z"] - palm["z"], at[2] - piece["y"] + palm["y"]]
    stage.expect(hand["nearest"] <= 0.3, f"the hand is at the piece: {hand['nearest']:.2f} m from it ({hand})")
    hand, held = press(stage, "grip l 1")
    stage.expect(held and hand["taken"] >= 1, f"a closed left hand takes it ({hand})")
    stage.look("taken")
    carry(stage, (-0.2, 1.5, 0.35))  # over the shoulder, which is 10 cm behind the eyes and 30 under: 25 cm behind it, a hand's breadth above
    hand, held = press(stage, "input clear")
    stage.expect(hand["stowed"] >= 1, f"a hand opened behind its shoulder stows the piece ({hand})")
    stage.expect(not held and hand["nearest"] > 0.3, f"the piece is neither in the hand nor lying near it ({hand})")
