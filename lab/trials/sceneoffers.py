def trial(stage):
    """Survey two idle native samples for traversal, vehicle, stamina and equipment tests. Never dismount or equip."""
    def sample():
        return dict(held=stage.ask("arms").get("held"), vitals=stage.ask("vitals"),
                    ride_offer=stage.ask("vr", "status").get("ride_offer"),
                    controls=stage.ask("arms", "inputs"), line=stage.ask("arms", "zipline"),
                    equipment=stage.ask("arms", "equipment"), builders=stage.ask("gun", "equipment", "builders"))

    before = sample()
    stage.pause(1)
    after = sample()
    stage.note(scene_samples=[before, after])
    action = (before["held"] or {}).get("action")
    if type(action) is not int or (after["held"] or {}).get("action") != action:
        stage.unknown("no stable native action for this scene")
    for row in (before, after):
        controls = row["controls"]
        if controls.get("ok") is not True or controls.get("action") != action or not isinstance(controls.get("offers"), list):
            stage.unknown("the current player action has no readable list of native offers")
    stage.expect(before["controls"]["offers"] == after["controls"]["offers"],
                 "the same native inputs are offered in two idle samples")
    stage.picture("offers")
