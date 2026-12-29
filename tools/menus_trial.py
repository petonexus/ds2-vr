"""What the trials of the issues 157, 158 and 159 share: a live switch, the load that he carries, and a mouse over the menus."""
import gate_trial as gate

SETTLED = "done", "in_order", "refused"


def switch(stage, name, value):
    stage.ask("set", name, str(value))


def settle(stage):
    return (stage.ask("arms").get("cargo") or {}).get("settle") or {}


def load(stage):
    """What is in each slot, once two looks agree. A piece on its way is in none of them."""
    seen = []

    def still():
        seen.append(stage.ask("arms", "cargo"))
        return seen[-1].get("ok") and len(seen) > 1 and seen[-1] == seen[-2]

    if not gate.comes(stage, still, 5):
        stage.unknown(f"the load cannot be read, or never stands still: {seen[-1]}")
    return seen[-1]


def ask_to_settle(stage):
    """Asks once and says what came of it, as the word of SETTLED whose count rose."""
    before = settle(stage)
    reply = stage.ask("arms", "settle")
    if not reply.get("ok"):
        stage.unknown(f"the wish was not taken: {reply}")
    rose = lambda: next((word for word in SETTLED if settle(stage)[word] > before[word]), None)
    came = gate.comes(stage, rose, 3)
    now = settle(stage)
    if came in (None, "refused"):
        stage.unknown(f"the game's thread did not get to it: {now}")
    return {**now, "last": came, "why": now["last"]}


def screen(stage):
    """VR on over an open page, so that the simulator has a picture."""
    reply = stage.ask("vr", "on")
    if "state" not in reply or not gate.comes(stage, lambda: stage.ask("vr", "status")["state"] in ("screen", "eyes"), 30):
        stage.broken(f"VR shows nothing over the page: {reply}")


def point(stage, name, x, y):
    """The mouse over one place, with its picture. `changed` is against the page as it was with no mouse."""
    before = stage.ask("menu", "mouse")
    reply = stage.ask("menu", "point", str(x), str(y))
    if not reply.get("ok"):
        stage.unknown(f"the place was refused: {reply.get('why')}")
    stage.pause(1)
    now = stage.ask("menu", "mouse")
    stage.picture(name, full=True)
    return {"place": [x, y], "over": now["over"], "first": now["first"], "asked": now["tests"] - before["tests"],
            "pointed": now["pointed"] - before["pointed"], "mouse_used": now["mouse_used"], "pad_used": now["pad_used"],
            "changed": gate.differs(stage, "rest-2", name)}
