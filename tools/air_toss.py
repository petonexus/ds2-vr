"""One crate from the back into the right hand, tossed up, and the hand that closes again (issue 141)."""
from cargo_flight import right
from menus_trial import load
from pack_trial import every

LOW, HIGH = (.26, .95, -.42, 0, 60, 0), (.26, 1.50, -.42, 0, 60, 0)
FLIES = .17  # seconds of the stroke that are left once the fist has opened


def toss(stage, person, wait):
    """What became of the crate and of all pieces. `wait`: seconds until the hand closes, or None for a hand that stays open."""
    stage.ask("arms", "drop")
    person.act(1.5, r=LOW, fist_r=(1, 0))
    before, held = right(stage)
    if not held or not before.get("held_id"):
        stage.broken("need a crate from the back in the right hand")
    had = every(load(stage))
    person.act(.36, r=HIGH, fist_r=(0, 0), late=.36 - FLIES - .02, close=.02)
    person.act(wait or .8)
    if wait:
        person.act(.15, fist_r=(1, 0), close=.04)
    person.act(1)
    (after, held), has = right(stage), every(load(stage))
    return dict(wait=wait, thrown=after["thrown"] - before["thrown"], back=held and after.get("held_id") == before["held_id"],
                gap_ms=round(1000 * person.gap), had=had, has=has, air=stage.ask("arms")["cargo"].get("air") or {})
