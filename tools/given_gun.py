"""Guns that no saved scene has: `gun.give` lets the game make them in the place of a long gun of a save copy."""
import re
from itertools import groupby

from ammo_weapon import AmmoWeapon
from stage import Failed

TRADE = re.compile(r"gun\.give: gun (\d+) (.+), in the place of (\d+)$")


def wheel_of(stage):
    if not stage.context.get("scene_sha256"):
        stage.unknown("use a named save copy: this trial trades one of its guns")
    stage.sim_patience = 40  # the game stands still while it loads some of them
    stage.context.update(restore_private_scene=True, trades=[])  # until given_back() says otherwise: a gun that stays is there for the trials after this one
    return AmmoWeapon(stage)


def last_trade(stage):
    """The newest line of the mod's log on a trade of guns, with its time."""
    lines = [line for line in stage.ask("log", "300").get("lines") or [] if TRADE.search(line)]
    return lines[-1] if lines else ""


def give(stage, model):
    """Has the game make this gun. Before it, the log is read for what became of the trade before this one."""
    stage.weapon(False)
    stage.context["trades"].append(last_trade(stage))
    stage.ask("set", "gun.give", str(model))
    stage.pause(1.2)


def drawn(stage, wheel, model, *, slot=None):
    """Has the game make this gun and draws it. False if the game does not offer it afterwards."""
    give(stage, model)
    return stage.weapon(True) and any(choice["model"] == model and (slot is None or choice["slot"] == slot)
                                      for choice in wheel.offered())


def put_back(stage):
    try:
        stage.context["trades"].append(last_trade(stage))
    finally:
        stage.ask("set", "gun.give", "0")  # the mod trades back by itself as soon as the hand is empty, also if what follows here fails
    stage.sim("input clear")
    stage.weapon(False)


def whole(trades):
    """Whether these lines of the log, the first from before the trial, tell of a gun that went through each trade and came back itself."""
    links = [TRADE.search(line) for line in trades[1:]]
    if len(links) < 2 or not all(links) or len(set(trades)) < len(trades) or any(link[2] != "is carried now" for link in links):
        return False
    return all(one[1] == next_one[3] for one, next_one in zip(links, links[1:])) and links[-1][1] == links[0][3]


def given_back(stage):
    """The last line of a trial that passed, after put_back(). The scene is loaded again unless the log tells of the whole way there and
    back: in S035 the old gun was "carried already", and the given one stayed for the next trial."""
    trades = stage.context["trades"]
    try:
        stage.until("the old gun back", lambda: last_trade(stage) != trades[-1], 3)
    except Failed:
        pass
    trades.append(last_trade(stage))
    if whole(trades):
        stage.context["restore_private_scene"] = False
    else:
        stage.note(given_gun_stays=trades)


def read(stage):
    """The game's state (5 is charging, 6 firing), the bullets the mod has counted, and the rounds on the wrist while it shows any."""
    gun, wrist = stage.ask("gun"), stage.ask("vr", "status").get("wrist_ammo") or {}
    return (gun.get("gun") or {}).get("state"), gun.get("shots") or 0, wrist.get("loaded") if wrist.get("shown") else None


def charged(stage, model, name, grip, seconds):
    """What leaves while the trigger is held (`early`) and after it (`spent`), and the game's states from the end of the hold on. `early` is
    None if nothing counted at the end of the hold: a count from after it says nothing about the hold."""
    stage.sim(f"grip r {grip}"), stage.pause(.8)
    _, shots, rounds = read(stage)
    if not rounds:
        stage.unknown(f"the wrist shows no rounds of {model} before the pull {name}: nothing is said about it")
    stage.sim("trigger r 1"), stage.pause(seconds)
    held = read(stage)
    seen = [held]
    stage.sim("trigger r 0")
    if name == "long":
        stage.picture("beam")  # for the eye alone. It takes a while, so the pull after it, the same but for the grip, is the one read closely
    ends = stage.clock() + 2
    while stage.clock() < ends:
        stage.pause(.02), seen.append(read(stage))
    states = [now for now, _ in groupby(row[0] for row in seen)]
    stage.sim("grip r 0"), stage.pause(1)
    early, start = held[1] - shots, rounds if held[2] is None else held[2]
    if held[2] is not None:
        early = max(early, rounds - held[2])
    elif seen[-1][1] == shots:
        early = None  # the mod counts no bullet of this gun
    left = [row[2] for row in seen[1:] if row[2] is not None] or [start]  # a gun may leave the hand with its last round
    return dict(states=states, early=early, spent=max(start - left[-1], seen[-1][1] - held[1]))
