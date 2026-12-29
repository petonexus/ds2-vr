"""The left fist that goes to the mouth twice, as he showed it on 23 December 2026, and the canteen of the wheel."""
import math

CANTEEN = 200  # its slot in the wheel of items, which the game does not have
REST, MOUTH, OUT = (-.24, 1.0, -.14), (.02, 1.62, -.18), (-.08, 1.46, -.53)  # the left grip: at his side, at the lips, and between the two


def hand(at):
    return f"hand l grip pose {at[0]:.4f} {at[1]:.4f} {at[2]:.4f} 0 70 0"


def status(stage):
    """The mod reads the game only while somebody asks, so the first answer may be an old one."""
    stage.ask("drink", "status")
    stage.pause(.3)
    return stage.ask("drink", "status")


def from_wheel(stage, wheel, page):
    """The canteen is the last item of the tools. Y takes it with nothing in any hand, and the first hand at the mouth drinks."""
    stage.note(canteen=(seen := {"asks": status(stage).get("asks", 0)}))
    asks = seen["asks"]
    while CANTEEN not in page["slots"]:
        if not page.get("more"):
            stage.unknown(f"the wheel has no canteen: {page}")
        page = wheel.next_page(page["page"])
    seen["page"] = page
    wheel.highlight(page, None, slot=CANTEEN)
    stage.picture("canteen")
    stage.press("y", 145)
    stage.pause(.3)
    stage.expect(not stage.ask("gun", "equipment").get("open"), "the wheel gives it and closes")
    wheel.close()
    stage.pause(1)
    stage.expect(status(stage).get("asks", 0) == asks, "a hand that hangs drinks nothing")
    stage.sim(hand(MOUTH))
    seen["drinks"] = stage.until("the drink from the wheel", lambda: (now := stage.ask("drink", "status")).get("drinks") and now, 5)
    # The game brings it from the hip into the left hand, half a second after the drink began. Before that no hand has anything.
    seen["in_hand"] = stage.until("the canteen in the left hand", lambda: (now := stage.ask("drink", "status")).get("left", 9) < .15 and now, 3)
    stage.look("drinks")
    stage.expect(seen["drinks"]["asks"] == asks + 1, f"it is asked for once: {seen['drinks']}")
    stage.hands()


def goes(stage, seen, name, times, closes):
    """To the mouth so many times, 0.5 s each way. `closes`: "before" the hand leaves his side, only "there", or not at all. Then what the
    game does for 6 s, or for 1.5 when it should do nothing."""
    def way(to, start):
        for part in range(1, 31):
            share = .5 - .5 * math.cos(math.pi * part / 30)
            stage.sim_sample(hand([a + (b - a) * share for a, b in zip(start, to)]))
    stage.sim("grip l 0", hand(REST))
    stage.pause(.5)
    if closes == "before":
        stage.sim("grip l 1")
        stage.pause(.3)
    at = REST
    for time in range(times):
        way(MOUTH, at)
        if closes == "there":
            stage.sim("grip l 1")
        stage.pause(.2)
        if time + 1 < times:
            if closes == "there":
                stage.sim("grip l 0")
            way(at := OUT, MOUTH)
    rows, began, drinks = [], stage.clock(), closes == "before" and times == 2
    while (after := stage.clock() - began) < (6 if drinks else 1.5):
        rows.append({"at": round(after, 2), "way": name, **stage.ask("drink", "status")})
        if drinks and after > 1.6 and not seen.get("looked"):
            seen["looked"] = bool(stage.look("drinks"))
        stage.pause(.1)
    seen["rows"] += rows
    stage.hands()
    stage.pause(4)  # past the time that the second one may take
    return rows
