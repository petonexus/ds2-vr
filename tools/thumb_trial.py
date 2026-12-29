"""A closed hand with its thumb up, as the glove is drawn."""
import math

HAND = (-0.12, 1.4, -0.42, 0, 90, 0)  # upright, 42 cm before the eyes, as he holds it for a like
LEANS = (0.12, 1.4, -0.42, 0, 40, 0)


def run(stage):
    stage.head()
    stage.hands(left=HAND, right=(-HAND[0], *HAND[1:]))
    # Until a controller has said once that a thumb is on it, none that is missing means a thumb up (thumb_known in src/xr/action_sync.cpp).
    stage.sim("input clear", "thumbrest l on", "thumbrest r on")
    stage.pause(0.3)

    def tips(name, side, *pressed):
        """Where each fingertip of this hand is from its wrist, with a picture."""
        stage.sim("input clear", *pressed)
        stage.pause(0.6)
        stage.look(name)
        now = stage.ask("arms")
        if (now.get("held") or {}).get(side):
            stage.unknown("a hand holds a strap or a piece, and then its fingers are the game's")
        written = now.get("written") or {}
        found, wrist = (written.get("fingertips") or {}).get(side), (written.get("joints") or {}).get(f"{side}_wrist")
        if not found or not wrist:
            stage.broken("not on foot: the game draws no fingers")
        return {finger: [a - b for a, b in zip(tip["model"], wrist["model"])] for finger, tip in found.items()}

    try:
        for side in ("left", "right"):
            hand = side[0]
            stage.ask("set", "idea.thumbup", "0")
            rest = tips(f"{side}_open", side)
            gone = lambda now: {finger: round(100 * math.dist(now[finger], rest[finger]), 1) for finger in now}
            before = gone(tips(f"{side}_before", side, f"grip {hand} 1"))
            stage.expect(before["index"] < 0.5 and before["thumb"] < 0.5, f"{side}, turned off: only the grip's fingers close: {before}")
            stage.ask("set", "idea.thumbup", "1")
            up = tips(f"{side}_up", side, f"grip {hand} 1")
            over = round(100 * (up["thumb"][2] - max(up[finger][2] for finger in up if finger != "thumb")), 1)
            stage.note(**{side: {"moved": gone(up), "thumb_over_the_fist": over}})
            stage.expect(gone(up)["index"] > 2.5, f"{side}: the index finger closes too: {gone(up)}")
            stage.expect(over > 3, f"{side}: the thumb stands {over} cm over the fist")
            down = gone(tips(f"{side}_down", side, f"grip {hand} 1", f"thumbrest {hand} on"))
            stage.expect(down["index"] < 0.5, f"{side}: a thumb on the controller is no thumb up: {down}")
        stage.sim("input clear")
        stage.hands(left=HAND, right=LEANS)
        stage.ask("set", "idea.thumbup", "0")
        rest = tips("leans_before", "right", "grip r 1")
        stage.ask("set", "idea.thumbup", "1")
        leans = gone(tips("leans", "right", "grip r 1"))
        stage.expect(max(leans.values()) < 0.5, f"a closed hand that leans keeps its fingers as they were: {leans}")
    finally:
        stage.ask("set", "idea.thumbup", "1")  # as the mod starts it
        stage.sim("input clear")
