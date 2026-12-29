from human_gun import FRONT, Rifle


def trial(stage):
    """A rifle in two unsteady hands: dot, barrel and bullet agree while turning and walking, and the left hand holds on. Scene slope-2."""
    if stage.context.get("scene") != "slope-2":
        stage.broken("the rifle of this trial is carried in slope-2")
    rifle = Rifle(stage)
    person = rifle.person
    stage.ask("path", "start")
    try:
        rifle.draw()
        rifle.shoot("one hand")
        rifle.take()
        rifle.hold("on arriving")
        rifle.shoot("two hands")
        rifle.shoot("led aside", l=(FRONT[0] + .08, FRONT[1] + .05, *FRONT[2:]))
        stage.look("led-aside")
        person.act(.15, turn=(1, .1))
        person.act(.5, turn=(0, 0), head=(0, 1.7, 0, 22, -6, 0))
        rifle.hold("after a turn")
        rifle.shoot("after a turn")
        rifle.shoot("walking", walk=(0, .7))
        rifle.hold("walking")
        person.act(.5, walk=(0, 0))
        rifle.lose_left()
        rifle.hold("after the headset lost the hand for a moment")
        rifle.shoot("after losing the hand")
        rifle.verdict()
    finally:
        stage.ask("path", "stop")
        rifle.away()
