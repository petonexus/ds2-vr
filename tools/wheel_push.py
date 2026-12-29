"""The push of the right stick that opens the wheel of items over the wrist."""
from stage import Failed


def push_open(stage, what, read, tries=4):
    """Pushes up until `read` gives a page. The wheel takes only a fresh push, made while the wrist is read, and it is not read while the
    game puts a weapon away. So a push that opens nothing is made again, as a person would. The trial's row says how many it took, and
    what kept the wrist from being read when none did."""
    def state():
        return dict(blocked=(stage.ask("vr", "status").get("wrist_monitor") or {}).get("blocked"), gun=stage.ask("gun").get("gun"),
                    held=stage.ask("arms").get("held"))
    for push in range(1, tries + 1):
        before = state() if push == tries else None
        stage.stick(0, 1, "r")
        try:
            page = stage.until(what, read, 1)
        except Failed:
            if push == tries:
                stage.note(no_wheel=dict(before=before, after=state()))
                raise
        else:
            if push > 1:
                stage.note(wheel_pushes=push)
            return page
        finally:
            stage.stick(0, 0, "r")
        stage.pause(.5)
