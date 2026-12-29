"""The player's room, by hand and by talk: the terminal asked for at the ring on the left wrist, and a talk that gives the room back."""
from menu_trial import HAND, on_the_watch
from human_motion import watch
from room_trial import MOST_PAGES, arrive, losses, names_stay, neutral, pages, pictures, status, sweep

WRIST = watch(HAND)           # the left hand of somebody who reads his watch
LOOK = {"yaw": 10, "pitch": -44}
ON, OFF = .02, .25            # metres from the finger to the watch
TALK = 307                    # the choice at the first place that talked to somebody in his session (Y)
SIDE = 60                     # degrees to the left, away from the wrist


def ring(stage):
    return status(stage)[1].get("ring") or {}


def close_pages(stage):
    for _ in range(MOST_PAGES):
        if not pages(stage):
            return
        stage.press("b", 250)
        stage.pause(1.2)
    stage.expect(not pages(stage), "B closes the terminal")


def finger(stage, gap):
    stage.hands(left=WRIST, right=on_the_watch(WRIST, gap))
    stage.pause(.6)


def ring_prompt(stage):
    """No prompt for the terminal before the eyes. Its words stand at the wrist while the player looks at it, and a finger on it opens
    the terminal, as it opens the game's menu everywhere else. Looking elsewhere, the same finger does nothing."""
    height = neutral(stage)  # and the scene stays for the next trial: the room was as before after the terminal (S125)
    stage.hands()
    arrive(stage)
    given_back = losses(stage)
    try:
        names_stay(stage, given_back, 2)
        stage.look("ahead")
        rest = ring(stage)
        stage.note(ring_rest=rest)
        stage.expect(rest.get("offered"), f"the game offers the terminal here, and the mod knows it: {rest}")
        stage.expect(not rest.get("shows"), "with the hands at rest nothing says so")
        native = status(stage)[0].get("native_prompts")
        stage.expect(not native, f"and the game's own prompt is out of the picture: {native}")

        stage.head(yaw=SIDE, y=height)
        finger(stage, OFF)
        finger(stage, ON)
        stage.expect(not ring(stage).get("shows"), "no words while he looks elsewhere")
        stage.expect(not pages(stage), "a finger on a wrist that he does not look at opens nothing")
        finger(stage, OFF)

        stage.head(**LOOK, y=height)
        stage.until("the words at the wrist", lambda: ring(stage).get("shows"), 3)
        stage.pause(.6)
        stage.picture("wrist")  # for a person: too little lies far away down there for the judge of depth (S126, rest-down)
        stage.expect(not pages(stage), "a look alone opens nothing")

        before = ring(stage).get("touches", 0)
        finger(stage, ON)
        opened = stage.until("the terminal", lambda: pages(stage), 5)
        stage.note(ring_pages=opened)
        stage.expect(ring(stage).get("touches", 0) == before + 1, "one touch asks once")
        stage.pause(1)
        stage.picture("terminal")
    finally:
        stage.hands()
        stage.head(y=height)
    close_pages(stage)
    arrive(stage)
    names_stay(stage, given_back)
    stage.look("back")


def talk_and_back(stage, patience=150):
    """The talk at the first place, on the flat screen from its first word to its last, and then first person with the names again."""
    height, seen, answers = neutral(stage), {}, []
    stage.context["restore_private_scene"] = True
    stage.note(talk_seen=seen, talk_answers=answers)
    stage.hands()
    room = arrive(stage)
    given_back = losses(stage)
    row = next((row for row in sweep(stage, height) if row["action"] == TALK), None)
    if row is None:
        stage.unknown(f"nobody to talk to at place {room['place']} in this save")
    stage.head(yaw=row["yaw"], pitch=row["pitch"], y=height)
    stage.pause(.5)
    stage.press("y", 300)
    stage.until("the talk", lambda: status(stage)[1].get("place") is None or pages(stage), 5)
    stage.until("the flat screen for it", lambda: status(stage)[0].get("state") == "screen", 4)
    stage.head(y=height)
    began, waits = stage.clock(), [stage.clock()]

    def back():
        """Its answers are marks of the game too (action 156), without a place: Y goes on talking and B goes back, as the recording of
        25 December 2026 shows. A, which this pressed at first, takes neither. B, once they have stood for two seconds."""
        room = status(stage)[1]
        if room.get("place") is not None:
            return True
        if not room.get("marks"):
            waits[0] = stage.clock()
        elif stage.clock() - waits[0] >= 2:
            answers.append({"after_s": round(stage.clock() - began, 1), "marks": room["marks"], "action": room.get("action")})
            stage.press("b", 250)
            waits[0] = stage.clock()
        return False
    stage.until("the room again after the talk", back, patience)
    spoke = round(stage.clock() - began, 1)
    arrive(stage)
    stage.note(talk_s=spoke, first_person_after_s=round(stage.clock() - began - spoke, 1))
    names_stay(stage, given_back, 20)  # in his session they were lost only after the terminal, and never here
    pictures(stage, "after", height, seen)
