def heights(stage, seconds=1.5):
    """The game's camera, final tracked eyes and neutral view, each over the body, in metres."""
    stage.pause(seconds)
    frame = stage.ask("path", str(stage.ask("path")["count"] - 1))["frames"][-1]
    eyes = stage.ask("view")["last"]["record"]["position"][2]
    return tuple(round(height - frame[22], 2) for height in (frame[4], eyes, frame[13]))


def trial(stage):
    """Bending the knees in the room crouches the player and standing up stands it, the view crouching with the game.

    The right stick pushed down still crouches and stands, as before."""
    stage.until("the head taken", lambda: stage.ask("vr", "status")["first_person"], 15)  # a head that bends before is not the game's
    stage.ask("path", "start")
    standing = heights(stage, 0.5)
    stage.head(y=1.25)  # the session may have begun with the simulator's head at 1.6 m: low enough either way
    down = heights(stage)
    stage.head(y=1.42)  # still bent, 18 to 28 cm down: the player stays down
    bent = heights(stage)
    stage.head(y=1.7)
    up = heights(stage)
    for push in (-1, 0):  # a tap of the stick down toggles the crouch, as the game's own button does
        stage.stick(0, push, side="r")
        stage.pause(0.2)
    stick = heights(stage, 2.5)
    for push in (-1, 0):
        stage.stick(0, push, side="r")
        stage.pause(0.2)
    again = heights(stage, 2.5)
    stage.ask("path", "stop")
    stage.note(standing=standing, down=down, bent=bent, up=up, stick=stick, again=again)
    stage.look("end")
    stage.expect(standing[0] - stick[0] > 0.25 and abs(standing[0] - again[0]) < 0.1,
                 f"the stick crouches and stands: the game's camera at {standing[0]}, {stick[0]} and {again[0]} m")
    stage.expect(standing[0] - down[0] > 0.25, f"a head 35 to 45 cm down crouches: the game's camera from {standing[0]} to {down[0]} m")
    stage.expect(standing[0] - bent[0] > 0.25, f"a head still bent stays crouched: {bent[0]} m")
    stage.expect(abs(standing[0] - up[0]) < 0.1, f"a head back up stands: {up[0]} m")
    stage.expect(standing[1] - down[1] > 0.25, f"the view goes down with the game's crouch: {standing[1]} and {down[1]} m")
    stage.expect(standing[1] - down[1] < 0.65, f"the eyes only go down once: {standing[1]} and {down[1]} m")
    stage.expect(standing[1] - bent[1] > 0.25, f"the view stays crouched while the head is still bent: {bent[1]} m")
    stage.expect(abs(standing[1] - up[1]) < 0.15, f"the view stands with the game: {up[1]} m")
    stage.expect(standing[1] - stick[1] > 0.25 and abs(standing[1] - again[1]) < 0.1,
                 f"the stick alone lowers and raises the eyes: {standing[1]}, {stick[1]} and {again[1]} m")
