def right(stage):
    now = stage.ask("arms")
    if not (now.get("cargo") or {}).get("ready"):
        stage.broken("not on foot, or the game's hands are not as this build has them")
    hand = {**(cargo := now["cargo"]["right"]), "nearest": 9 if cargo["nearest"] is None else cargo["nearest"]}  # none if none is free
    return hand, now["held"]["cargo_right"]


def press(stage, *lines):
    for line in lines:
        stage.sim(line)
        stage.pause(2)
    return right(stage)

def carry(stage, at):
    stage.hands(right=(*at, 0, 0, 0))
    stage.pause(1)
    return right(stage)[0]

def trial(stage):
    """A right hand closed at a free piece, on the floor too, takes it, the piece follows the hand, and the open hand puts it down.
    On foot, with cargo."""
    hand, held = press(stage, "input clear")
    throws = hand["thrown"]
    if hand["nearest"] > 2:  # none near: the back gives one to the right hand, and a close and an open put it down
        stage.ask("arms", "drop")
        hand, held = press(stage, "grip r 1", "input clear")
    if held or hand["nearest"] > 2:
        stage.broken(f"no free piece within a step, and none came off the back ({hand})")
    piece = hand["nearest_at"]
    at = [piece["x"], piece["z"], -piece["y"]]  # the simulator's x right, y up, z back
    for _ in range(2):  # where the piece should be, then by what the controller missed: the arm need not reach it
        palm = (hand := carry(stage, at))["palm"] or piece
        at = [at[0] + piece["x"] - palm["x"], at[1] + piece["z"] - palm["z"], at[2] - piece["y"] + palm["y"]]
    stage.expect(hand["nearest"] <= 0.3, f"the hand is at the piece: {hand['nearest']:.2f} m from it ({hand})")
    hand, held = press(stage, "grip r 1")
    stage.expect(held and hand["taken"] >= 1, f"a closed hand takes it ({hand})")
    stage.look("taken")
    places = [(carry(stage, (x, 1.3, -0.35))["held_at"] or piece).values() for x in (0.2, 0.2, 0.4)][1:]  # in front, as the take ends
    moved = sum((a - b) ** 2 for a, b in zip(*places)) ** 0.5
    stage.expect(abs(moved - 0.2) < 0.05, f"the piece follows the hand 20 cm: {100 * moved:.0f} cm")
    hand, held = press(stage, "input clear")
    stage.expect(not held and hand["put_down"] >= 1, f"an open hand puts it down ({hand})")
    stage.expect(hand["thrown"] == throws, "a still hand stays a put-down")
