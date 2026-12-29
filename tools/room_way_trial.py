"""The player's room in the ship: the ways out of its first person, by the setting of the VR panel and through the game's menu, and the
same menu on the way through the ship. In the room the menu button is short for the game and long for the VR panel."""
from board_return_trial import apart
from room_trial import MOST_PAGES, arrive, faces, losses, names_stay, neutral, over_shoulders, pages, pictures, status
from stage import Failed, Unknown

ROW = "setting.19"  # "First person in the room", in the first group: tests/unit/ds2/panel_tests.cpp holds the number
KEY = "room_first_person"
SAME = .04  # metres that the eyes may stand elsewhere over the shoulders after a menu
KEPT = 15  # degrees that the view may face another way from the body after it. The terminal once left it 90 aside
LONG = 1300  # milliseconds of the menu button that ask for the panel there
OPEN = 6  # seconds under the panel. It once took the room's interface away, and the flat screen had the place 1.5 s later


def on_screen(stage):
    return status(stage)[0].get("state") == "screen"


def click(stage, name, what, test):
    """The right hand's laser on an item of the VR panel, and the trigger."""
    def aimed():  # an item may move as it fades in
        if at := stage.ask("panel", "where", name).get("at"):
            stage.point(at)
        return at and stage.ask("panel").get("hovered") == name
    stage.until(f"the right ray hovers {name}", aimed, 5)
    stage.sim("trigger r 1")
    stage.pause(.2)
    stage.sim("trigger r 0")
    stage.until(what, test, 5)


def open_panel(stage, press):
    """The panel with the row of the room on view, as the player gets there."""
    panel = lambda *words: stage.ask("panel", *words)
    press()
    stage.until("the VR panel opens in the room", lambda: panel().get("open"), 3)
    if panel().get("tab") != "settings":
        click(stage, "tab.settings", "the settings show", lambda: panel().get("tab") == "settings")
    if not panel("where", f"{ROW}.less").get("at"):
        click(stage, "group.0", "the comfort settings show", lambda: panel("where", f"{ROW}.less").get("at"))


def close_panel(stage):
    stage.press("b")
    stage.until("B closes the panel", lambda: not stage.ask("panel").get("open"), 3)
    stage.hands()


def flat_and_back(stage):
    """The setting of the VR panel takes the flat screen and gives first person back, both by hand in the room, where the panel opens
    over either picture. Nothing in the room is chosen by it."""
    stage.hands()
    here = arrive(stage)["place"]
    try:
        open_panel(stage, lambda: stage.press("menu", LONG))
        stage.expect(status(stage)[0].get("state") == "eyes" and not pages(stage), "a held press opens the panel over first person, and no menu of the game")
        stage.pause(.6)
        stage.look("panel")
        click(stage, f"{ROW}.less", "the flat screen once the setting is off", lambda: on_screen(stage))
        stage.pause(1)
        stage.picture("off")
        close_panel(stage)
        stage.pause(2)
        room = status(stage)[1]
        stage.note(room_flat=room)
        stage.expect(on_screen(stage) and not room.get("flat"), "the flat screen stays, and the report gives no fault for it")
        stage.expect(room.get("place") == here and not pages(stage), "the clicks chose nothing in the room and opened nothing")
        open_panel(stage, lambda: stage.press("menu", LONG))  # on the flat screen too
        stage.expect(on_screen(stage) and not pages(stage), "a held press opens the panel over the flat screen, and no menu of the game")
        click(stage, f"{ROW}.more", "the setting is on again", lambda: (stage.ask("panel").get("fit") or {}).get(KEY) == 1)
        close_panel(stage)  # the panel holds the controls, and the mod takes first person only once they are free
        stage.expect(arrive(stage)["place"] == here, "first person is back at the same place")
        stage.look("back")
    finally:  # each alone: one that fails neither stops the rest nor hides the failure that brought us here
        for undo in (lambda: stage.ask("panel", "close"), lambda: stage.ask("panel", "set", "room_first_person", "1"), stage.hands):
            try:
                undo()
            except Exception:
                pass


def panel_and_back(stage):
    """The VR panel over the room for longer than first person can do without the room's interface, closed by B and by the menu button.
    Nothing of the room goes with it. In his session of 26 December 2026 it cost him first person for the rest of the visit."""
    neutral(stage)
    stage.hands()
    here = arrive(stage)["place"]
    given_back = losses(stage)
    names_stay(stage, given_back, 2)
    panel, rows = lambda: stage.ask("panel").get("open"), []
    stage.note(room_panel=rows)
    try:
        for button in ("b", "menu"):
            stage.press("menu", LONG)
            stage.until("the VR panel opens in the room", panel, 3)
            end = stage.clock() + OPEN
            while stage.clock() < end:
                stage.pause(.5)
                now, room = status(stage)
                rows.append({"state": now.get("state"), "first_person": now.get("first_person"), "interface": room.get("interface"),
                             "marks": room.get("marks"), "panel": panel(), "pages": pages(stage)})
            if button == "b":
                stage.look("panel")
            stage.expect(all(row["panel"] and not row["pages"] for row in rows), f"the panel stays open, and no menu of the game: {rows[-1]}")
            stage.expect(all(row["first_person"] and row["interface"] and row["marks"] for row in rows),
                         f"first person, the room's interface and its names stay under the panel: {rows}")
            stage.press(button)
            stage.until(f"{button} closes the panel", lambda: not panel(), 3)
            names_stay(stage, given_back)
            stage.expect(status(stage)[1].get("place") == here and not pages(stage), "the press that closes the panel asks the game for nothing")
    finally:
        stage.ask("panel", "close")
        stage.hands()
    stage.look("back")


def menu_and_back(stage):
    """The game's menu from a place of the room or on foot: its page on the flat screen, and first person again as it was before."""
    room = status(stage)[1].get("place") is not None
    height, seen = neutral(stage), {}
    stage.note(menu_seen=seen)
    stage.hands()
    if room:
        arrive(stage)
    given_back = losses(stage)
    pictures(stage, "before", height, seen)
    gap, way = shoulders(stage), faces(stage) if room else None
    if room:
        stage.press("menu")
    else:
        stage.game_menu()
    try:
        opened = stage.until("a page of the game's menu", lambda: pages(stage), 5)
    except Failed:
        now = status(stage)[1]
        stage.expect(not (now.get("ring") or {}).get("offered"), f"the menu button opens the terminal that the game offers here: {now}")
        stage.unknown(f"the menu button opens nothing here: {now}")
    stage.until("the flat screen under the menu", lambda: on_screen(stage), 3)
    stage.pause(1)
    stage.picture("menu")
    stage.note(menu_pages=opened)
    for _ in range(MOST_PAGES):
        if not pages(stage):
            break
        stage.press("b", 250)
        stage.pause(1.2)
    stage.expect(not pages(stage), "B closes the menu")
    if room:
        arrive(stage)
        names_stay(stage, given_back)
    else:
        stage.until("first person after the menu", lambda: status(stage)[0].get("first_person"), 10)
    pictures(stage, "after", height, seen)
    again = shoulders(stage)
    stage.note(menu_shoulders=[gap, again])
    if room:
        turned = faces(stage)
        stage.note(view_left_of_body_deg=[way, turned])
        stage.expect(apart(way, turned) < KEPT, f"the view faces the same way from the body after the menu: {way} and {turned} degrees")
    if gap is None or again is None:
        stage.unknown("the shoulders were not read on both sides of the menu")
    stage.expect(all(abs(a - b) < SAME for a, b in zip(gap, again)), f"the eyes stand over the shoulders as before the menu: {gap} and {again} m")


def shoulders(stage):
    try:
        return over_shoulders(stage)
    except Unknown:
        return None


def walk_ship(stage, legs=4):
    """On foot in the ship: ahead for three seconds and a quarter turn, four times. What the game takes away on the way, and why."""
    height, seen, rows = neutral(stage), {}, []
    stage.context["restore_private_scene"] = True
    stage.note(ship_seen=seen, ship_rows=rows)
    stage.hands()
    if status(stage)[1].get("place") is not None:
        stage.broken("start on foot in the ship, not at a place of the player's room")
    pictures(stage, "start", height, seen)
    for leg in range(1, legs + 1):
        try:
            stage.stick(0, 1)
            for _ in range(6):
                stage.pause(.5)
                now, room = status(stage)
                rows.append({"leg": leg, "first_person": now.get("first_person"), "screen": now.get("screen_reason"),
                             "place": room.get("place"), "pages": pages(stage), "offers": now.get("input_offers")})
        finally:
            stage.stick(0, 0)
        pictures(stage, f"leg-{leg}", height, seen)
        stage.stick(1, 0, "r")
        stage.pause(.25)
        stage.stick(0, 0, "r")
        stage.pause(.5)
    lost = [row for row in rows if not row["first_person"]]
    stage.expect(not lost or status(stage)[0].get("first_person"), f"first person is back after what took it away: {lost[-1:]}")
