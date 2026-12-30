"""What he asked for after the headset test of 25 December 2026: the list from the right side of the back (issue 148), the label at
arm's length (140), what he reads at the wrist until he lowers it (139), and a slap that draws a gun out of his load (148)."""
import menus_trial as menus
from cargo_hands import bring, cargo, from_the_back
from gate_trial import comes
from human_motion import watch
from pack_trial import BEHIND, LOW, before_eyes, carried, close_list, every, go_to, listed, open_list, ready, status

SIDE = .30, 1.10, .26                  # behind his right side, 60 cm under the eyes of a player of 1.7 m
HANGS, REACHES = (0, 0, 0), (0, -30, 0)  # the fingers straight down, and 30 degrees back
EQUIPMENT = 5                          # core::CargoCare
CHEST = .16, 1.25, -.36
WRIST = -.06, 1.30, -.33               # as in human_wrist.py
LOOK, AWAY = (0, 1.7, 0, 10, -44, 0), (0, 1.7, 0, -75, -4, 0)


def rests(stage, turn, seconds=1.2):
    """Whether the list opens for the right hand that comes from the front and rests behind his right side, turned that way."""
    stage.hands()
    stage.pause(.4)
    stage.hands(right=(*SIDE, *turn))
    return comes(stage, lambda: listed(stage)["open"], seconds)


def short_reach(stage):
    """Stop 17 cm behind the eyes, between the holster and the old 20 cm limit, with and without a path."""
    def place(z):
        stage.hands(right=(.30, 1.10, z, *REACHES))

    stage.hands()
    stage.pause(.4)
    place(.17)
    stage.expect(not comes(stage, lambda: listed(stage)["open"], .6), "a jump to the short position alone opens nothing")
    place(-.10)
    stage.pause(.25)
    shown = status(stage)["cargo_list_frames"]
    place(.09)
    stage.pause(.10)
    place(.17)
    stage.expect(comes(stage, lambda: listed(stage)["open"], 1.2), "a short tracked reach opens the list before 20 cm")
    stage.until("the short reach to display rows", lambda: listed(stage)["rows"] and status(stage)["cargo_list_frames"] > shown, 2)
    stage.note(short_reach_cm=17, short_list_frames=status(stage)["cargo_list_frames"] - shown)
    close_list(stage)


def run_side(stage):
    have = ready(stage)
    if not have["back"] or have["right"]:
        stage.unknown("start with cargo on the back and the right hand empty")
    menus.switch(stage, "idea.side", 1)
    try:
        stage.expect(not rests(stage, HANGS), "a hand that only hangs beside and behind him opens nothing")
        stage.expect(rests(stage, REACHES), "one whose fingers point back opens the list from his right side")
        stage.until("its rows", lambda: listed(stage)["rows"], 2)
        stage.look("from-the-side")
        close_list(stage)
        short_reach(stage)
        stage.pause(.6)
        stage.expect(carried(stage) == have, "reading and closing the short list leaves every piece in place")
        menus.switch(stage, "idea.side", 0)
        stage.expect(not rests(stage, REACHES), "and with the switch off only the middle of the back does")
        close_list(stage)
        open_list(stage, "middle")
        close_list(stage)
    finally:
        menus.switch(stage, "idea.side", 1)
        stage.hands()


def away(stage):
    """Metres from his eyes to the near face of the box in his hand, as the label has it."""
    return (cargo(stage)["cargo"]["label"] or {}).get("away")


def at_arms_length(stage, hands):
    """Holds the piece with its near face 53 to 64 cm from the eyes. The first one off the back of this scene is a long gun, whose end came
    to 18 cm as it pointed at the eyes, so the hand is turned until the piece lies across."""
    tried = []
    for turn in (0, 0, 0), (90, 0, 0), (0, 90, 0), (0, 0, 90), (-90, 0, 0):
        ahead = .70  # of the middle of the piece
        for _ in range(3):
            before_eyes(stage, hands, ahead, turn)
            far = away(stage)
            tried.append(dict(turn=turn, ahead=round(ahead, 2), away=far))
            if far and .53 <= far <= .64:
                stage.note(tried=tried)
                return far
            ahead += .585 - far if far else -.10  # none is farther than the mod reads
            if not .45 <= ahead <= .95:
                break
    stage.note(tried=tried)
    stage.unknown(f"this piece cannot be held with its near face 53 to 64 cm from the eyes: {tried}")


def let_go(stage):
    """The trial ends with an empty hand: one that still held its piece kept the scene from coming back."""
    stage.sim("grip r 0", "trigger r 0")
    comes(stage, lambda: not carried(stage)["right"], 5)


def run_far(stage):
    """The label comes for a box 53 to 64 cm away that moves all the time."""
    ready(stage)
    stage.context["restore_private_scene"] = True
    from_the_back(stage)
    try:
        far_label(stage)
    finally:
        let_go(stage)


def far_label(stage):
    hands = {"left": (-.35, 1.0, -.15, 0, 0, 0), "right": LOW}
    stage.hands(**hands)
    far = at_arms_length(stage, hands)
    x, y, z, *turn = hands["right"]
    stage.hands(**{**hands, "right": LOW})
    stage.pause(.6)
    began, shown = stage.clock(), status(stage)["cargo_label_frames"]
    for i in range(60):  # 6 cm to each side, at 25 cm a second
        step = i % 24
        aside = .01 * (step if step <= 6 else 12 - step if step <= 18 else step - 24)
        stage.sim_forget(f"hand r grip pose {x + aside:.4f} {y:.4f} {z:.4f} {' '.join(map(str, turn))}")
        stage.pause(.04)
    seconds, frames = stage.clock() - began, status(stage)["cargo_label_frames"] - shown
    stage.hands(**hands)
    stage.look("arms-length", full=True)
    stage.note(away=far, seconds=seconds, frames=frames)
    stage.expect(frames >= 40 * seconds, f"the label is there while the box moves at arm's length ({frames} frames in {seconds:.1f} s, {far:.2f} m away)")
    before_eyes(stage, hands, 1.05, turn)
    stage.pause(.5)
    then, now = away(stage), status(stage)["cargo_label_frames"]
    stage.pause(.6)
    stage.note(farthest=then)
    if not then or then >= .74:  # the arm of the body may be too short for that
        stage.expect(status(stage)["cargo_label_frames"] == now, f"and goes when he holds the box farther away ({then})")
    stage.hands(**{**hands, "right": LOW})
    stage.pause(.5)
    now = status(stage)["cargo_label_frames"]
    stage.pause(.6)
    stage.expect(status(stage)["cargo_label_frames"] == now, "and with the box beside the thigh")


def slap(stage, hands):
    """The open left hand strikes the held piece from the left at 2.5 metres a second, and goes back."""
    x, y, z = hands["right"][:3]
    for i in range(1, 9):
        stage.sim_forget(f"hand l grip pose {x - .45 + .055 * i:.4f} {y:.4f} {z:.4f} 0 0 0")
        stage.pause(.022)
    stage.pause(.4)
    stage.hands(**hands)


def take_out(stage, piece, name):
    """This piece of his load comes out of the list into the right hand."""
    now = [row["id"] for row in open_list(stage, name)]
    if piece not in now:
        stage.unknown(f"the piece {piece} is no longer on him: {now}")
    go_to(stage, now.index(piece))
    stage.sim("grip r 1")
    if not comes(stage, lambda: carried(stage)["right"] == [piece], 5):
        stage.unknown(f"the piece {piece} does not come into the hand")


def back_on(stage):
    """The hand opens at the shoulder, and its piece goes onto the back."""
    stage.hands(right=(.2, 1.5, .35, 0, 0, 0))
    stage.pause(1)
    stage.sim("grip r 0")
    comes(stage, lambda: not carried(stage)["right"], 5)


def label_of(stage, piece):
    """The label of this held piece, or None: one that reaches far toward the eyes has none."""
    label = comes(stage, lambda: (now := cargo(stage)["cargo"]["label"]) and now["id"] == piece and now, 2)
    if label and not label.get("goal_on"):
        stage.unknown("label.goal is 1, but the mod did not find the game's functions for it")
    return label


def run_goal(stage):
    """Takes one piece after the other from his back: a parcel of an order says where it goes, and each piece has its own line or none."""
    ready(stage)
    stage.context["restore_private_scene"] = True
    slaps = slapped(stage)["on"]
    menus.switch(stage, "idea.slap", 0)  # these hands jump: on 26 December the free one drew a gun as it went past
    stage.ask("set", "label.goal", "1")
    try:
        list_there(stage)
        goal_of_each(stage)
    finally:
        stage.ask("set", "label.goal", "0")
        menus.switch(stage, "idea.slap", int(slaps))
        let_go(stage)


def list_there(stage):
    """Written down and not judged: on 26 December the list did not open at the scene slope, and nothing said why. One refused frame or a
    gap of 250 ms wipes that the hand was seen empty in front, and then no wait behind the back opens it. So each reach begins in front."""
    seen = []
    for name, pose in (("behind", BEHIND),) * 3 + (("side", (*SIDE, *REACHES)),):
        if name == "side" or not any(row["there"]["open"] for row in seen):
            seen.append(reach(stage, name, pose))
            stage.note(list_there=seen)
    stage.hands()
    stage.pause(.5)


def reach(stage, name, pose):
    """The open hand in front, then there. What the list asks of him at the end of both, and the first moment at which it was refused."""
    row = dict(reach=name, refused=None)
    for part, hands, most in (("front", {}, 1), ("there", {"right": pose}, 1.5)):
        stage.hands(**hands)
        began = stage.clock()
        while part not in row:
            stage.pause(.1)
            now, went = may_list(stage), round(stage.clock() - began, 2)
            if not row["refused"] and (not now["rests"] or now["holds"] or now["near"]):
                row["refused"] = dict(now, part=part, after_s=went)
            if went >= most or part == "there" and now["open"]:
                row[part] = dict(now, after_s=went)
    return row


def may_list(stage):
    """At rest on foot, as for the catalogue of the wheel, and the right hand empty with nothing near. No answer is a refusal too."""
    now = stage.ask("arms")
    body, held = now.get("cargo") or {}, now.get("held") or {}
    hand = body.get("right") or {}
    return dict(open=bool((body.get("list") or {}).get("open")), rests=bool(stage.ask("gun", "equipment").get("ok")), action=held.get("action"),
                holds=held.get("cargo_right"), near=hand.get("near"), nearest=hand.get("nearest"), nearest_id=hand.get("nearest_id"), palm=hand.get("palm"))


def same_line(a, b):
    """Two readings, by the length of the name and by the metres, for he sways a little. None is a label without the line."""
    if not a or not b:
        return a is b
    far, further = a["metres"] or 0, b["metres"] or 0
    return a["name_bytes"] == b["name_bytes"] and abs(far - further) <= 2 + .1 * far


def goal_is_whole(stage, goal):
    """The line of the piece in the hand has both halves, and goes with the switch."""
    stage.pause(.4)
    stage.look("goal", full=True)  # whether the words are those of the game's own menu, only an eye can say
    stage.expect(goal["name_bytes"] > 0, f"the place has a name ({goal})")
    stage.expect(goal["metres"] is not None and 0 <= goal["metres"] < 20000, f"and is as far away as a place of this map can be ({goal})")
    stage.ask("set", "label.goal", "0")
    gone = comes(stage, lambda: (now := cargo(stage)["cargo"]["label"]) and now["goal"] is None, 1.5)
    stage.expect(gone, "with the switch off the label is as before")
    stage.ask("set", "label.goal", "1")
    stage.pause(.5)


def goal_of_each(stage):
    """Until two parcels had different lines and a piece after a parcel had none. What this copy does not offer is written down, not claimed."""
    hands = {"left": (-.35, 1.0, -.15, 0, 0, 0), "right": LOW}
    said, first, other, went, last = [], None, None, False, None
    while carried(stage)["back"] and len(said) < 8 and not (first and other and went):
        from_the_back(stage)
        piece = (carried(stage)["right"] or stage.unknown(f"the hand lost what came from the back, after {said}"))[0]
        stage.hands(**hands)
        stage.pause(.4)
        before_eyes(stage, dict(hands), .45)
        label = label_of(stage, piece)
        goal = label and label["goal"]
        said.append(dict(id=piece, label=bool(label), care=((label or {}).get("facts") or {}).get("care"), goal=goal))
        stage.note(goals=said)
        if goal and not first:
            first = goal
            goal_is_whole(stage, goal)
        elif goal and not other and not same_line(first, goal):
            other = goal
            stage.look("goal-of-another", full=True)
        elif label and not goal and last:
            went = True
            stage.look("no-goal", full=True)
        last = goal
        stage.hands(**hands)
        stage.sim("grip r 0")
        comes(stage, lambda: not carried(stage)["right"], 5)
        stage.hands()
        stage.pause(.5)
    tools = [row for row in said if row["care"] == EQUIPMENT]
    if wrong := [row for row in tools if row["goal"]]:
        stage.expect(False, f"the line goes with the piece: a tool belongs to no order ({wrong} in {said})")
    if not first:
        stage.unknown(f"no piece of an order among {len(said)} from his back, {len(tools)} of them tools: {said}")
    stage.note(changes=bool(other), goes=went)  # false: not offered here, so his headset has to say it


def slapped(stage):
    return cargo(stage)["cargo"]["slap"]


def run_slap(stage):
    """Takes the pieces of equipment out of the list one after another until the slapped one is a gun, which must then be drawn."""
    have = ready(stage)
    stage.context["restore_private_scene"] = True
    try:
        draw_by_slap(stage, have)
    finally:
        menus.switch(stage, "idea.slap", 1)
        stage.sim("grip r 0", "trigger r 0")
        if ready_gun(stage, 5):
            stage.weapon(False)
        let_go(stage)


def ready_gun(stage, seconds):
    """The gun in the hand once the game is done with the draw, or None. Before that the game hears no press to put it away."""
    gun = lambda: stage.ask("gun").get("gun") or {}
    return comes(stage, lambda: (now := gun()).get("state") in (2, 4) and now, seconds) or None


def goes_away(stage, piece, have):
    """His own way back, a short Y on the left controller. The run S111 pressed three times within 7 s of the draw and called
    the gun stuck, but the press after those put it away."""
    stage.sim("grip r 0", "trigger r 0")
    began = stage.clock()
    stage.sim("btn y press 150")
    gone = comes(stage, lambda: not stage.ask("gun").get("gun"), 8)
    away_ms = round((stage.clock() - began) * 1000)
    stage.expect(gone, "a short Y puts the slapped gun away again")
    then = carried(stage)
    stage.expect(not then["right"] and set(every(have)) - {piece} <= set(every(then)), f"and nothing else leaves him ({have} became {then})")
    return {"away_ms": away_ms, "listed_again": piece in every(then)}


def draw_by_slap(stage, have):
    rows = open_list(stage, "guns")
    close_list(stage)
    tools = [row for row in rows if row["fits"] and not row.get("settles") and (row.get("facts") or {}).get("care") == EQUIPMENT]
    if not tools:
        stage.unknown("no equipment on this copy that fits the right hand")
    tools.sort(key=lambda row: row["facts"].get("kilos") or 0)
    said, guns = [], 0
    for piece in [row["id"] for row in tools[:1] + tools[:0:-1]][:5]:  # a light one, and then the heaviest
        menus.switch(stage, "idea.slap", 0)  # until both hands are in place: one that jumps there may strike the piece as well
        take_out(stage, piece, f"take{len(said)}")
        hands = {"left": (CHEST[0] - .45, *CHEST[1:], 0, 0, 0), "right": (*CHEST, 0, 0, 0)}
        stage.hands(**hands)
        stage.pause(.5)
        menus.switch(stage, "idea.slap", 1)
        stage.pause(1)
        before = slapped(stage)
        stage.expect(before["on"], "the switch is on")
        slap(stage, hands)
        comes(stage, lambda: slapped(stage)["count"] > before["count"], 1)
        comes(stage, lambda: not slapped(stage)["waits"], 6)
        after = slapped(stage)
        said.append({"id": piece, **after})
        stage.note(slaps=said)
        stage.expect(after["count"] == before["count"] + 1, f"one slap is felt once ({before} then {after})")
        if after["guns"] == before["guns"]:
            stage.expect(carried(stage)["right"] == [piece], "what is no gun stays in the hand")
            back_on(stage)
            continue
        guns += 1
        began = stage.clock()
        gun = ready_gun(stage, 8)
        said[-1].update(gun=gun, ready_ms=round((stage.clock() - began) * 1000))
        stage.pause(1)  # for a notice of its own to stand in the picture
        stage.look(f"drawn-{guns}")
        stage.expect(after["drawn"] == before["drawn"] + 1 and gun, f"the slapped gun is drawn ({after})")
        said[-1].update(goes_away(stage, piece, have))
        stage.note(slaps=said)
        if guns == 2:
            break
    if not guns:
        stage.unknown(f"none of the pieces that were slapped is a gun of his, or the mod does not know it in the hand: {said}")


def reads(stage, seconds=.5):
    """Whether what he reads at the wrist stood in the headset during the next moments."""
    before = status(stage)["wrist_upper_frames"]
    stage.pause(seconds)
    return status(stage)["wrist_upper_frames"] - before > 20 * seconds


def run_stays(stage):
    stage.until("first person", lambda: status(stage)["first_person"], 15)
    if stage.ask("gun").get("gun"):
        stage.broken("start with empty hands")
    up, low = watch(WRIST), (-.24, 1.0, -.16, 8, 25, 0)
    menus.switch(stage, "idea.raised", 1)
    try:
        def look():
            stage.head(*LOOK[3:5])
            stage.hands(left=up)
            stage.until("what he reads at the wrist", lambda: reads(stage), 4)
        look()
        stage.look("read")
        stage.head(*AWAY[3:5])
        stage.pause(1.5)
        stage.expect(reads(stage), "he looks far aside with the wrist up, and it stays")
        stage.look("aside")
        stage.head(*LOOK[3:5])
        stage.expect(reads(stage), "and is there as he looks back")
        stage.head(0, -4)
        stage.hands(left=low)
        stage.pause(.7)
        stage.expect(not reads(stage), "a lowered wrist puts it away")
        menus.switch(stage, "idea.raised", 0)
        look()
        stage.head(*AWAY[3:5])
        stage.pause(.8)
        stage.expect(not reads(stage), "without the switch the look aside does")
    finally:
        menus.switch(stage, "idea.raised", 1)
        stage.head()
        stage.hands()
