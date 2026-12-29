import math

# How far each grip is from the neutral eyes, and beside and below them: the hands of a player who looks at the backs of the gloves
# and stretches his arms. In the headset on 2026-12-22 (voice 7:14 to 7:40) they went to and fro between 49 and 67 cm.
AHEAD = (.35, .45, .55, .65, .75)
OUT, DOWN = .16, .10


def trial(stage):
    """Both hands go from 35 to 75 cm ahead of the eyes, palms forward, and the gloves with them. The pictures show the knuckles."""
    neutral = stage.neutral_height()
    for ahead in AHEAD:
        level = math.sqrt(ahead**2 - OUT**2 - DOWN**2)
        stage.hands(left=(-OUT, neutral - DOWN, -level, 90, 180, 0), right=(OUT, neutral - DOWN, -level, -90, 180, 0))
        stage.pause(.8)
        name = f"at{round(100 * ahead)}"
        arms = stage.ask("arms")
        now = (arms.get("retarget") or {}).get("current") or {}
        if not (now.get("left") and now.get("right")):
            stage.broken("not on foot: the game draws no arms")
        stage.look(name, full=True)
        stage.note(**{name: {"solved": {side: now[side] for side in ("left", "right")}, "eyes": now["anchor"],
                             "grips": {side: now[side + "_grip"] for side in ("left", "right")},
                             "written": (arms.get("written") or {}).get("joints"), "knuckles": (arms.get("written") or {}).get("knuckles")}})
