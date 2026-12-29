from air_toss import toss
from cargo_flight import right
from human_motion import Person

WAITS = None, .28, .36, .22, .32  # seconds from the last of the stroke (air_toss.FLIES) to the closing. The first toss only shows what the game says of a crate in the air


def trial(stage):
    """The game's move into a slot takes a crate that he has just tossed up, in the air, and no piece is lost or there twice. Also what +0x83, +0xE8 and +0xEC say on its way. Scene slope-2, on a copy of the save."""
    stage.context["restore_private_scene"] = True  # the crates that nobody caught lie on the ground
    stage.until("first person", lambda: stage.ask("vr", "status")["first_person"], 15)
    if right(stage)[1]:
        stage.broken("start with an empty right hand")
    person, rows = Person(stage, 11), []
    try:
        stage.note(tosses=rows)
        for wait in WAITS:
            if stage.ask("set", "cargo.catch", str(int(wait is not None))).get("ok") is not True:
                stage.broken("the mod has no live switch cargo.catch")
            rows.append(toss(stage, person, wait))
            person.act(.8, fist_r=(0, 0))
            if rows[-1]["back"]:
                break
        if not any(row["thrown"] and row["air"].get("seen") for row in rows):
            stage.unknown(f"no toss left the hand, or the mod did not follow it: {rows}")
        met = [row for row in rows[1:] if row["thrown"] and sum(row["air"].get("tries", ()))]
        if not met:
            stage.unknown(f"no closing hand met a crate in the air: {rows}")
        stage.expect(met[-1]["back"] and met[-1]["air"]["caught_by"] == 1, f"the crate is in the hand a second later: {met}")
        stage.expect(met[-1]["has"] == met[-1]["had"], f"and he has the same pieces as before the toss, each once: {met}")
    finally:
        stage.sim("input clear")
        stage.hands()
