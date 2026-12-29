from human_run import LIGHT, SWING, Runner


def trial(stage):
    """Arms that swing make a walking player run, and jump when both go up. The click of the stick works as before. Scene slope."""
    stage.until("first person", lambda: stage.ask("vr", "status")["first_person"], 15)
    stage.look("standing")
    runner, go, stay = Runner(stage), (0, 1), (0, 0)
    try:
        runner.swing("arms alone", 2)
        runner.rest("arms down", 1.5, walk=stay)
        runner.rest("walk", 2.5, walk=go)
        runner.about()  # each leg goes back over the last one
        runner.swing("run before the jump", 1, walk=go)
        runner.throw_up("arms thrown up")
        runner.swing("run after the jump", 1, walk=go)
        runner.about()
        for name, how, fist in (("swing", SWING, (0, 0)), ("light swing", LIGHT, (0, 0)), ("closed fists", SWING, (1, .9))):
            runner.swing(name, 2.5, how, walk=go, fist_l=fist, fist_r=fist)
            runner.rest(f"rest after {name}", 1.3, fist_l=(0, 0), fist_r=(0, 0))
            runner.about()
        runner.rest("walk before the click", .7, walk=go)
        runner.click("click")
        runner.rest("run by the click", .8)
        runner.swing("swing during it", 1.2)
        runner.rest("arms at rest after it", 1)
        runner.click("click again")
        runner.rest("walk after the click", 1)
        stage.look("end")
    finally:
        stage.ask("path", "stop")
        stage.sim("input clear")
        stage.hands()
    runner.verdict()
