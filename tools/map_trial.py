"""The game's map moved by closed hands (issue 151): what reaches the game's pad, and which way the picture of the map then goes.

The game never says where its map is, so only the picture can answer that. Six patches of the first picture are looked for in the
second one, at several sizes. They lie to the left of the middle, for the page has its boxes on the right (kept picture
the-games-menu of run S119), and those stand still. The map is seen at a slant, so its far part goes less than its near one."""
import functools
import math

import scenes
from gate_trial import comes
from stage import lens_of, rise_of

LB, RB = 0x0100, 0x0200
APART, JOINED = .15, .08            # of each hand from the middle, in metres
WIDE, TALL, SMALL = 400, 180, 250   # the part of the picture with the screen, in the pixels that are compared; so many to a tangent of 1
PATCHES = [(x, y) for x in (63, 113, 163) for y in (53, 127)]
SIZES = (.6, .7, .8, .9, 1, 1.1, 1.25, 1.4, 1.7)
ALIKE, LEAST = .7, 4                # of a patch and what is found for it; and the least way that is one


def hand(x, y=1.35):
    return (x, y, -.40, 0, 0, 0)


def grey(stage, name, record):
    """The part of the left eye's picture where the flat screen stands before a head that looks ahead."""
    import numpy as np
    from PIL import Image
    (left, right), (top, bottom) = lens_of(record)[:2], rise_of(record)
    with Image.open(stage.folder / f"{name}_left.png") as picture:
        w, h = picture.size
        box = [(left + side * WIDE / 2 / SMALL) / (left + right) * w for side in (-1, 1)], [(top + side * TALL / 2 / SMALL) / (top + bottom) * h for side in (-1, 1)]
        middle = picture.convert("L").crop([round(box[axis][end]) for end in (0, 1) for axis in (0, 1)])
        return np.asarray(middle.resize((WIDE, TALL), Image.BILINEAR), dtype=np.float32)


def found(patch, where):
    """The place in `where` that is most like the patch, and how much: 1 is the same but for its light."""
    import numpy as np
    (tall, wide), own = patch.shape, patch - patch.mean()
    size = float(np.sqrt((own * own).sum()))
    if size < 40:  # a patch of one colour is anywhere
        return None

    def sums(values):
        """Of every window as large as the patch."""
        total = np.pad(values.astype(np.float64), ((1, 0), (1, 0))).cumsum(0).cumsum(1)
        return total[tall:, wide:] - total[:-tall, wide:] - total[tall:, :-wide] + total[:-tall, :-wide]

    spread = np.sqrt(np.maximum(sums(where * where) - sums(where) ** 2 / patch.size, 1))
    along = np.fft.irfft2(np.fft.rfft2(where) * np.fft.rfft2(own, where.shape).conj(), where.shape)[:spread.shape[0], :spread.shape[1]]
    like = along / (spread * size)
    at = np.unravel_index(int(like.argmax()), like.shape)
    return float(like[at]), at[1] + wide / 2, at[0] + tall / 2


def change(before, after, sizes=(1,)):
    """How far the map went between two pictures, to the right and down, and how much larger it became. None when no three patches
    tell the same."""
    from statistics import median

    import numpy as np
    from PIL import Image
    best = None
    for size in sizes:
        rows, side = [], max(16, round(32 * size))
        for x, y in PATCHES:
            patch = np.asarray(Image.fromarray(before[y - 16:y + 16, x - 16:x + 16]).resize((side, side), Image.BILINEAR), dtype=np.float32)
            place = found(patch, after)
            if place and place[0] >= ALIKE:
                rows.append((place[0], place[1] - WIDE / 2 - (x - WIDE / 2) * size, place[2] - TALL / 2 - (y - TALL / 2) * size))
        if len(rows) < 3:
            continue
        ways = [median(row[i] for row in rows) for i in (1, 2)]
        near = 3 + .35 * max(map(abs, ways))
        agree = [row for row in rows if max(abs(row[1] - ways[0]), abs(row[2] - ways[1])) <= near]
        score = sum(row[0] for row in agree)
        if len(agree) >= 3 and (best is None or score > best[0]):
            best = score, dict(right=round(float(ways[0]), 1), down=round(float(ways[1]), 1), size=size, patches=len(agree))
    return best and best[1]


def grown(before, after):
    """How much larger the map became, None when the pictures do not say. A patch of a map that came nearer is seldom found again, for
    names come up over it. So then the larger picture is looked for in the smaller one (run S120, 001)."""
    went = change(before, after, SIZES)
    if went:
        return went["size"]
    back = change(after, before, SIZES)
    return back and round(1 / back["size"], 2)


class Map:
    def __init__(self, stage):
        self.stage, self.seen, self.answers = stage, 0, {}
        stage.note(map_answers=self.answers)

    def pad(self):
        now = self.stage.ask("pad", "status")
        if not (now.get("ok") and now.get("xr") and now.get("fresh")):
            self.stage.unknown(f"the pad is not the headset's while the map is open ({now})")
        return now

    def pad_with(self, *controls):
        """The pad once the game has read one of these, or as it is after half a second."""
        last = {}
        comes(self.stage, lambda: last.update(self.pad()) or any(last[control] for control in controls), .5)
        return last

    def shot(self):
        self.seen += 1
        self.stage.pause(.5)
        record = self.stage.picture(name := f"map{self.seen}", full=True)
        return grey(self.stage, name, record)

    def open(self):
        stage = self.stage
        stage.hands(hand(-APART), hand(APART))
        stage.game_menu()
        if not comes(stage, lambda: scenes.steady(stage.ask("menu")) == scenes.TERMINAL, 12):
            stage.unknown(f"the menu did not open on the map ({stage.ask('menu').get('pages')})")
        stage.pause(scenes.UNFOLD)
        still = change(self.shot(), self.shot())
        stage.note(map_by_itself=still)
        if not still or max(abs(still["right"]), abs(still["down"])) >= LEAST:
            stage.unknown(f"the map is not the same in two pictures with no hand on it ({still})")

    def close(self):
        stage = self.stage
        stage.sim("input clear")
        if pages := stage.ask("menu").get("pages"):
            stage.press("b" if tuple(pages) == scenes.SYSTEM_ALONE else "menu")  # a menu that lost its map: docs/SAVES.md
            stage.until("the world after the map", lambda: stage.ask("vr", "status")["state"] == "eyes", 15)
        stage.hands()

    def drag(self, way, seconds=.25):
        """The right hand closes and goes 10 cm to the right or up, waits, and opens. What the pad had, and which way the map went."""
        stage, (x, y) = self.stage, (.1, 0) if way == "right" else (0, .1)
        for longer in (1, 2, 4):
            before = self.shot()
            stage.sim("grip r 1")
            stage.pause(.15)
            quiet = self.pad()
            stage.hands(hand(-APART), hand(APART + x, 1.35 + y))
            pushed = self.pad_with("lx", "ly")
            stage.pause(seconds * longer)
            stage.sim("grip r 0")
            stopped = comes(stage, lambda: (now := self.pad())["lx"] == now["ly"] == 0, .3)
            stage.hands(hand(-APART), hand(APART))
            went = change(before, self.shot())
            stage.note(**{f"drag_{way}_{longer}": dict(quiet=quiet, pushed=pushed, went=went)})
            stage.expect(quiet["lx"] == quiet["ly"] == 0, "a hand that closes and stays moves nothing")
            along, across = (pushed["lx"], pushed["ly"]) if way == "right" else (pushed["ly"], pushed["lx"])
            stage.expect(along < -9000 and abs(across) < -along / 3, f"a closed hand that goes 10 cm {way} pushes the view the other way ({pushed['lx']}, {pushed['ly']})")
            stage.expect(not (quiet["buttons"] | pushed["buttons"]) & (LB | RB), "and changes no tab")
            stage.expect(stopped, "the map stops as the hand opens")
            if not went:
                break  # too far for the picture, or another one: a longer pull is no better
            moved = went["right"] if way == "right" else -went["down"]
            if abs(moved) >= LEAST:
                self.answers[way] = "with the hand" if moved > 0 else "against the hand"
                return
        self.answers[way] = "not answered"

    def lost(self):
        """A hand that the headset loses lets the map go at once."""
        stage = self.stage
        stage.sim("grip r 1")
        stage.pause(.15)
        stage.hands(hand(-APART), hand(APART + .1))
        held = self.pad_with("lx")
        stage.hands(hand(-APART), None)
        now = comes(stage, lambda: (now := self.pad())["lx"] == now["ly"] == 0, .3)
        stage.sim("grip r 0")
        stage.hands(hand(-APART), hand(APART))
        stage.pause(.3)
        stage.expect(held["lx"] and now, "a hand that the headset loses lets the map go")

    def zoom(self, way):
        """Both hands closed go 20 cm apart or 14 cm together. One trigger, no push, and a map that is larger or smaller."""
        stage, to = self.stage, APART + .1 if way == "apart" else JOINED
        before = self.shot()
        stage.sim("grip l 1", "grip r 1")
        stage.pause(.15)
        stage.hands(hand(-to), hand(to))
        pulled = self.pad_with("lt", "rt")
        stage.pause(.25)
        stage.sim("grip l 0", "grip r 0")
        ended = comes(stage, lambda: (now := self.pad())["lt"] == now["rt"] == 0, .3)
        stage.hands(hand(-APART), hand(APART))
        grew = grown(before, self.shot())
        stage.note(**{f"zoom_{way}": dict(pulled=pulled, grew=grew)})
        wanted = (255, 0) if way == "apart" else (0, 255)
        stage.expect((pulled["rt"], pulled["lt"]) == wanted, f"hands {way} hold one trigger ({pulled['rt']} right, {pulled['lt']} left)")
        stage.expect(pulled["lx"] == pulled["ly"] == 0 and not pulled["buttons"] & (LB | RB), "two hands zoom without a push and without a tab")
        stage.expect(ended, "and the zoom ends as they open")
        self.answers[way] = "not answered" if grew in (None, 1) else "nearer" if grew > 1 else "farther"

    def both(self, name, move=0., turn=0., apart=0., seconds=.2):
        """Two closed hands go `move` metres to the right, turn by `turn` degrees like a wheel and `apart` each. The pad meanwhile, and the
        way of the map in the picture."""
        stage, quiet = self.stage, ("lx", "ly", "rx", "ry", "lt", "rt")
        before = self.shot()
        stage.sim("grip l 1", "grip r 1")
        stage.pause(.15)
        reach, tilt = APART + apart, math.radians(turn)
        way = reach * math.cos(tilt), reach * math.sin(tilt)
        stage.hands(hand(move - way[0], 1.35 + way[1]), hand(move + way[0], 1.35 - way[1]))
        held = self.pad_with("lx", "rx", "lt", "rt")
        stage.pause(seconds)
        stage.sim("grip l 0", "grip r 0")
        ended = comes(stage, lambda: not any((now := self.pad())[key] for key in quiet), .3)
        stage.hands(hand(-APART), hand(APART))
        went = change(before, self.shot())
        stage.note(**{f"both_{name}": dict(held=held, went=went)})
        for key, wanted in {"lx": -(move > 0), "rx": -(turn > 0), "rt": int(apart > 0), "ly": 0, "ry": 0, "lt": 0}.items():
            sign = (held[key] > 0) - (held[key] < 0)
            stage.expect(sign == wanted, f"two hands that {name} give {key} the way {wanted} ({held[key]})")
        stage.expect(not held["buttons"] & (LB | RB), "and change no tab")
        stage.expect(ended, "and all of it ends as they open")
        return went

    def tab(self, side, button):
        """A short squeeze of a hand that does not move is the tab's button, as it opens."""
        stage = self.stage
        stage.sim(f"grip {side} 1")
        stage.pause(.1)
        closed = self.pad()["buttons"] & (LB | RB)
        stage.sim(f"grip {side} 0")
        came = comes(stage, lambda: self.pad()["buttons"] & (LB | RB), .4)
        stage.expect(not closed and came == button, f"a short squeeze of the {side} hand changes the tab as it opens ({closed:#x}, {came:#x})")
        stage.pause(1)


def run_map(stage):
    stage.until("first person", lambda: stage.ask("vr", "status")["first_person"], 15)
    chart = Map(stage)
    try:
        chart.open()
        chart.drag("right")
        chart.drag("up")
        chart.lost()
        chart.zoom("apart")
        chart.zoom("together")
        chart.tab("r", RB)
        chart.tab("l", LB)
    finally:
        chart.close()
    said = chart.answers
    if "not answered" in said.values():
        stage.unknown(f"the pad had what it should, but the pictures do not say where the map went: {said}")
    # What to turn round in src/core/map_hands.h if a later version of the game has it another way.
    stage.expect(said["right"] == said["up"] == "with the hand", f"the map goes with the hand, or else turn round the push of the stick ({said})")
    stage.expect((said["apart"], said["together"]) == ("nearer", "farther"), f"hands apart bring it nearer, or else swap kZoomsIn and kZoomsOut ({said})")


def run_both(stage):
    """Two hands move, turn and zoom at once. The picture says whether the map turns with them: what lies to the left of its middle rises
    as it turns to the right."""
    stage.until("first person", lambda: stage.ask("vr", "status")["first_person"], 15)
    chart = Map(stage)
    stage.ask("set", "idea.mapboth", "1")
    try:
        chart.open()
        for seconds in (.2, .05, .5):  # nobody knows how fast the game turns it, and a map that turned far is not found again
            went = chart.both("turn", turn=35, seconds=seconds)
            if went and abs(went["down"]) >= LEAST:
                break
        chart.both("move", move=.1)
        chart.both("move, turn and part", move=.1, turn=35, apart=.08)
    finally:
        chart.close()
    if not went or abs(went["down"]) < LEAST:
        stage.unknown(f"the pad had what it should, but the pictures do not say which way the map turned: {went}")
    stage.expect(went["down"] < 0, f"the map turns with the hands, or else turn round the right stick in Carry (core/map_hands.h): {went}")


TIP_SHOWS, TIP_COMES, TIP_AWAY = 5, 1, 10  # seconds: Tutorial::kShowMs in src/core/tips.h, how soon it is there, and kAwayMs
TIP_DOES, TIP_AGAIN = .7, 3.2              # TipLearning::kHoldMs and kAgainMs, and some more
NEVER, UNTIL_LEARNED, ALWAYS = "0", "1", "2"  # core::TipsWhen


def tip_frames(stage):
    """How many times a tip or a sign was drawn. One count of the mod goes on for both, that of the last sign: a vehicle's until another has
    been seen (VrSession in src/ds2/vr_session.cpp), so the tips of a new game are in the vehicle's (S121/001)."""
    status = stage.ask("vr", "status")
    return status["site_hint_frames"] + status["ride_hint_frames"]


def run_tip(stage):
    """What closed hands do stands low at the left of the map, two tips after each other, each time that it opens until both gestures have
    worked three times. The button of the VR menu, here its number, starts it again, and its row says Never or Always."""
    stage.until("first person", lambda: stage.ask("vr", "status")["first_person"], 15)
    chart = Map(stage)
    frames = functools.partial(tip_frames, stage)

    def tried():
        return round(stage.ask("panel")["fit"]["tips_seen"])

    def quiet(why):
        before = frames()
        stage.pause(2)
        stage.expect(frames() == before, why)

    def again():
        """Whether a tip comes the next time that he opens the map."""
        chart.close()
        stage.pause(TIP_AWAY + 1)
        before = frames()
        chart.open()
        return comes(stage, lambda: frames() > before, TIP_COMES)

    def does(*sides, way=.1):
        """These hands close, go so many metres to their side, wait and open."""
        stage.sim(*(f"grip {side} 1" for side in sides))
        stage.pause(.15)
        stage.hands(hand(-APART - way * ("l" in sides)), hand(APART + way))
        stage.pause(TIP_DOES)
        stage.sim(*(f"grip {side} 0" for side in sides))
        stage.hands(hand(-APART), hand(APART))
        stage.pause(TIP_AGAIN)

    stage.ask("panel", "set", "tips", "1")
    stage.ask("panel", "set", "tips_when", UNTIL_LEARNED)
    stage.ask("panel", "set", "tips_seen", "32")  # all of it is learned
    try:
        chart.open()
        quiet("a gesture that he has learned has no tip")
        before, began = frames(), stage.clock()
        stage.ask("panel", "set", "tips_seen", "0")
        came = comes(stage, lambda: frames() > before, TIP_COMES)
        stage.picture("tip", full=True)  # first, so that a red one has its picture
        stage.expect(came, "started again, the tip of the map comes")
        stage.pause(TIP_SHOWS + 1 - (stage.clock() - began))
        stage.picture("tip_next", full=True)
        stage.pause(2 * TIP_SHOWS + 1 - (stage.clock() - began))
        stage.note(tip={"frames": frames() - before, "lasted": round(stage.clock() - began, 1)})
        quiet("both are over by themselves")
        stage.expect(tried() == 0, "to read them teaches nothing")
        does("r", way=0)
        stage.expect(tried() == 0, "nor does a hand that closes and stays")
        chart.close()
        stage.pause(1)
        chart.open()
        quiet("a map that opens again at once is no new time")
        stage.expect(again(), "the next time they come again")
        for _ in range(3):
            does("l", "r")
            does("r")
        stage.expect(tried() == 2, f"two gestures have worked ({tried()})")
        stage.expect(not again(), "three times each, and he has learned them")
        stage.ask("panel", "set", "tips_when", ALWAYS)
        stage.expect(again(), "Always shows them all the same")
        stage.ask("panel", "set", "tips_seen", "0")
        stage.ask("panel", "set", "tips_when", NEVER)
        stage.expect(not again(), "Never shows none")
    finally:
        chart.close()
        stage.ask("panel", "set", "tips_when", UNTIL_LEARNED)
        stage.ask("panel", "set", "tips_seen", "0")
