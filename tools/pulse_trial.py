"""What the hands feel by themselves: a close blow on the guard (issue 142) and the watch that calls (issue 138).

The simulator keeps the strongest vibration that each controller was given. The game's own vibration goes to the same hands, so it
is read beside it."""
import math

from cargo_hands import from_the_back
from gate_trial import comes
from human_guard import RAISED
from native_control_evidence import guard_sample, wait_on_foot

NEAR, MORE, FAR = .55, .15, .3     # core::GuardTicks: the least on the near side, more for a harder push, and what the far side keeps
NEWS, DANGER = .35, 1.0            # core::kNewsTick and kDangerTick
WAIT, NOTHING = 25, .02            # seconds that a scene gets to bring a blow, and a vibration that is none
LEVEL = .05                        # a push that goes sideways less than this has no side
RECORDED = {421, 475, 480}         # the close blows that a guard ever met in a recorded run: decima::CloseBlow must know these


def peaks(stage):
    state = stage.state()
    if "hapticL" not in state:
        stage.broken("the simulator of this opening does not say how the controllers vibrate: open the game again")
    return {"left": state["hapticL"]["peak"], "right": state["hapticR"]["peak"]}


def strength(stage):
    return (stage.ask("panel").get("fit") or {}).get("vibration_percent", 100) / 100


def expected(push, forward, up, share):
    """What each hand should feel of a push in the world, from a body that faces this way: core::GuardTicks after his own strength."""
    right = [forward[1] * up[2] - forward[2] * up[1], forward[2] * up[0] - forward[0] * up[2], forward[0] * up[1] - forward[1] * up[0]]
    aside, ahead = (sum(a * b for a, b in zip(push, axis)) for axis in (right, forward))
    level = math.hypot(aside, ahead)
    from_right = -aside / level if level > LEVEL else 0
    near = min(NEAR + MORE * math.hypot(*push), 1)
    return {side: min(1, share * near * (1 - (1 - FAR) * max(-toward, 0))) for side, toward in (("left", -from_right), ("right", from_right))}


def kinds(stage):
    return {row["kind"]: row for row in ((stage.ask("vr", "status").get("guard_hits") or {}).get("kinds") or ())}


def body(stage):
    frame = stage.ask("path", "marks", "latest")["frames"][-1]
    return frame[23:26], frame[26:29]


def run_blow(stage):
    """Raises the guard and waits for whoever strikes. No saved scene is known to have one near its start."""
    if not comes(stage, lambda: (stage.ask("vr", "status").get("guard_hits") or {}).get("ready"), 5):
        stage.expect(False, "the mod reads the blows that the game gives him")
    wait_on_foot(stage, "on_foot")
    share, seen, blows = strength(stage), stage.ask("arms", "guard").get("count", 0), []
    stage.note(blows=blows)
    stage.ask("path", "start")
    try:
        stage.hands(left=RAISED["l"], right=RAISED["r"])
        stage.pause(.4)
        guard_sample(stage, "raised", left=True, right=True)
        stage.sim("haptics clear")
        stage.ask("rumble")
        counts, began = kinds(stage), stage.clock()
        while stage.clock() - began < WAIT:
            stage.pause(.04)
            report = stage.ask("arms", "guard")
            hit = next((hit for hit in reversed(report.get("hits") or ()) if hit["serial"] > seen), None)
            if not hit:
                continue
            forward, up = body(stage)
            stage.pause(.25)  # both taps
            felt, game, now = peaks(stage), stage.ask("rumble"), kinds(stage)
            row = dict(hit=hit, forward=forward, up=up, felt=felt, game={side: game.get(side + "_felt", 0) * share for side in felt},
                       came=stage.ask("arms", "guard")["count"] - seen, guarded="left" in hit,
                       told=now.get(hit["kind"], {}).get("felt", 0) - counts.get(hit["kind"], {}).get("felt", 0))
            blows.append(row)
            stage.expect(row["told"] or not row["guarded"] or hit["kind"] not in RECORDED, f"a blow of kind {hit['kind']} on the guard reaches the hands")
            if row["guarded"] and row["told"] and row["came"] == 1:
                return judge(stage, row, share)
            seen, counts = stage.ask("arms", "guard")["count"], now
            stage.sim("haptics clear")
    finally:
        stage.sim("input clear")
        stage.ask("path", "stop")
        stage.hands()
    if not blows:
        stage.unknown(f"nobody struck him in {WAIT} s: this needs a save beside somebody who does")
    stage.unknown(f"blows came, but none alone, close and on the raised guard (kinds {sorted({row['hit']['kind'] for row in blows})})")


def judge(stage, row, share):
    """One close blow on the raised guard, and what both hands got of it."""
    push = row["hit"]["before"][:3]
    wanted, felt, game = expected(push, row["forward"], row["up"], share), row["felt"], row["game"]
    stage.note(wanted=wanted)
    near, far = sorted(wanted, key=wanted.get, reverse=True)
    stage.expect(felt[near] >= wanted[near] - .06, f"the {near} hand feels the blow ({felt[near]:.2f} for {wanted[near]:.2f})")
    if wanted[near] - wanted[far] < .1:
        stage.expect(felt[far] >= wanted[far] - .06, f"and the {far} hand too ({felt[far]:.2f} for {wanted[far]:.2f})")
        stage.unknown("the blow came from the front, so it does not say which side is which")
    if max(game.values()) > wanted[far] + .05:
        stage.unknown(f"the game shook the hands as well ({game}), so the sides cannot be told")
    stage.expect(abs(felt[far] - wanted[far]) < .06, f"the side that he was struck from feels more: {felt} for {wanted}")


def notices(stage):
    return stage.ask("vr", "status").get("notices") or {}


def run_watch(stage):
    """The mod reads the game's list of notices all the time. A message or a danger is felt in the left hand, all else in none."""
    stage.until("first person", lambda: stage.ask("vr", "status")["first_person"], 15)
    share, on = strength(stage), (stage.ask("panel").get("fit") or {}).get("watch_buzz", 1)
    first = notices(stage)
    stage.sim("haptics clear")
    stage.ask("rumble")
    stage.pause(5)
    still, felt, game = notices(stage), peaks(stage), stage.ask("rumble")
    looks, refused = (still.get(key, 0) - first.get(key, 0) for key in ("looks", "refused"))
    stage.note(notices_first=first, notices_still=still, felt_still=felt, game_still=game)
    stage.expect(looks >= 25, f"the mod looks at the game's notices some ten times a second ({looks} in 5 s)")
    stage.expect(refused <= looks * .1, f"and finds a list that it can trust ({refused} of {looks} refused)")
    if told(stage, first, still, felt, game, share, on):
        return
    stage.context["restore_private_scene"] = True
    stage.sim("haptics clear")
    stage.ask("rumble")
    put_down(stage)
    after = notices(stage)
    stage.note(notices_after=after)
    if after["lines"] == first["lines"]:
        stage.unknown("the game wrote no notice here, also none for a piece that he put down: the list is read, but no line of it was seen")
    if after["news"] + after["dangers"] > first["news"] + first["dangers"]:
        stage.unknown(f"a message came while the hands had their own ticks: {after}")
    stage.unknown(f"notices came and are counted, but none was a message, a call or a danger: {after['kinds']}")


def told(stage, first, now, felt, game, share, on):
    """Judges the first quiet seconds. True when a message or a danger came in them."""
    news, dangers = (now[key] - first[key] for key in ("news", "dangers"))
    if max(game.get("left_felt", 0), game.get("right_felt", 0)) > NOTHING:
        return False
    wanted = min(1, share * (DANGER if dangers else NEWS)) if on and (news or dangers) else 0
    stage.expect(felt["right"] <= NOTHING, f"the right hand feels nothing of the watch ({felt['right']:.2f})")
    stage.expect(abs(felt["left"] - wanted) <= .06, f"{news} messages and {dangers} dangers: the left hand feels {felt['left']:.2f} for {wanted:.2f}")
    return bool(news or dangers)


def put_down(stage):
    """A piece from the back into the right hand and to the ground beside him: what the game may write a line about."""
    stage.hands()
    if not stage.ask("arms", "cargo").get("back"):
        stage.unknown("the game wrote no notice here, and he has no piece on his back to put down for one")
    from_the_back(stage)
    stage.sim("grip r 0")
    stage.pause(2)
