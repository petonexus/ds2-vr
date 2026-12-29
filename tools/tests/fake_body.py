"""Clocked stand-in for the camera path and the periodic native pose readback."""
import re
from unittest import mock


def names():
    """A real stage refuses the name of a picture that is no file name, or that this trial has used."""
    used = set()

    def check(name, **_):
        if not re.fullmatch(r"[A-Za-z0-9_-]{1,40}", name) or name in used:
            raise ValueError(f"look names are new letters, digits, - and _: {name!r}")
        used.add(name)
        return mock.DEFAULT
    return check


def stamp(player, arms):
    tick = round(1000 * player.time) + 1
    arms["readback_current"] = True
    arms["retarget"]["active"] = True
    arms["retarget"]["current"].update(tick=tick, input_tick=tick, anchor={"eyes": [0, 0, 1.795]})
    arms["written"]["tick"] = arms["last"]["tick"] = arms["cargo"]["tick"] = tick
    for i, side in enumerate(("left", "right")):
        grip = player.hands[i]
        point = [grip[0], *player.wrist(grip, 1 if i else -1)[1:]] if grip else None
        arms["retarget"]["current"][f"{side}_grip"] = point
        hand = arms["cargo"][side]
        hand["held_tick"] = tick if hand["held_id"] else 0
        joints = arms["written"]["joints"]
        source = arms["last"]["joints"]
        source[side + "_shoulder"] = {"model": player.shoulder(-1 if side == "left" else 1)}
        solved = arms["retarget"]["current"][side]
        if solved:
            joints[side + "_elbow"] = {"model": solved["elbow"]}
            delta = [x - y for x, y in zip(source[side + "_wrist"]["model"], joints[side + "_wrist"]["model"])]
            for label in ("shoulder", "elbow"):
                joint = side + "_" + label
                source[joint] = {"model": [x + d for x, d in zip(joints[joint]["model"], delta)]}
    return arms


def path(player, after):
    f = player.path(max(player.frame, after))[-1]
    eye = player.camera(*player.seen())["position"]
    height = eye[2]
    if player.down and not (player.holds or player.doubles):
        height = 1.72 + player.head_y - player.neutral
    tick = round(1000 * player.time) + 1
    f[1] = tick + 123456  # QPC and the arms clock do not share their origin.
    return dict(count=f[0], recording=True, frames=[f], marks=[[tick, f[0], *player.where, height]])


def ride(player):
    if player.riding_board and player.driving:
        return dict(board_visit=3, stereo_unique=player.pairs, flat_or_fading=8, invalid_projection=0, heads_guessed=0,
                    xr_empty=0, xr_failures=0, board_submission_exit_tick=0)
    return {}
