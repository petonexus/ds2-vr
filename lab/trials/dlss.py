def trial(stage):
    """Both eyes go through the game's own DLSS, at rest and while the head turns."""
    stage.expect(stage.ask("view", "pair")["pulse"].get("dlss"), "the pair is drawn smaller, for DLSS")
    stage.look("rest")
    stage.sim("head orbit 60 2000")
    stage.look("turning", moved="rest")
    stage.pause(2)
    stage.head()
    stage.look("back", moved="turning")
