import sys

sys.path.insert(0, "tools")
import gate_trial as gate  # noqa: E402
import menus_trial as menus  # noqa: E402


def trial(stage):
    """In first person the game offers a like for a structure of somebody else, the mod gives it without a button, once, and nobody shouts. Any scene beside such a structure."""
    stage.context["restore_private_scene"] = True
    stage.until("first person", lambda: stage.ask("vr", "status")["first_person"], 15)
    like = lambda word="status": stage.ask("like", word)
    menus.switch(stage, "like.thumb", 1)
    try:
        if not gate.comes(stage, lambda: like().get("ok") and like()["on"], 3):
            stage.unknown("the game's step for a like was not found, or its switch does not answer")
        start = like()
        stage.pause(1)
        begun = like()
        stage.note(start=start, begun=begun, answer="not answered")
        stage.expect(begun["looks"] > start["looks"], "the game's step runs in first person")
        if not gate.comes(stage, lambda: like()["offered"], 4):
            now = like()
            stage.note(answer="nothing on offer", now=now)
            stage.unknown(f"no like on offer here: {now.get('things')} things could get one, the nearest at {now.get('nearest')} m")
        stage.look("offered")  # whether the game shows its own hint, and with which picture
        asked = like("ask")
        stage.expect(asked["taken"], f"a wish is taken while one is on offer: {asked}")
        gate.comes(stage, lambda: like()["given"] > begun["given"] or like()["lost"] > begun["lost"], 2)
        given = like()
        stage.note(given=given, answer="given" if given["given"] > begun["given"] else "lost")
        stage.look("given")
        stage.expect(given["given"] == begun["given"] + 1, f"one like: {given}")
        stage.pause(1)
        again = like("ask")
        stage.note(again=again)
        stage.expect(not again["taken"], f"the same structure gets no second one: {again}")
    finally:
        menus.switch(stage, "like.thumb", 1)
