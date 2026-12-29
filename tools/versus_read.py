"""What the bursts of `lab/trials/versus.py` show. usage: versus_read.py <trial folder> ...

Everything is read from what the simulator received, so the mod's own frames and OFXR's are judged alike."""
import json
import math
import sys
from pathlib import Path

import numpy as np
from PIL import Image

SAME = .35  # mean grey levels between two pictures of a still head: under it nothing new arrived. Set from the still parts


def frames(folder, name):
    """The records of one burst in the order they were shown, with the path that their pictures share."""
    found = sorted(Path(folder).glob(f"vs-{name}_[0-9]*.json"), key=lambda path: int(path.stem.rsplit("_", 1)[1]))
    return [(json.loads(path.read_text(encoding="utf-8")), path.with_suffix("")) for path in found]


def picture(stem, eye="right"):
    return np.asarray(Image.open(f"{stem}_{eye}.png").convert("RGB"), np.float32)


def yaw(q):
    """Degrees to the left of a turn about the upright axis, from x y z w."""
    return math.degrees(2 * math.atan2(q[1], q[3]))


def between(a, b):
    """Degrees between two turns."""
    return math.degrees(2 * math.acos(min(1, abs(sum(x * y for x, y in zip(a, b))))))


def shown_views(record):
    return [view for view in record["submittedProjectionViews"]]


def bare(record):
    """Share of the lens, in percent, that the submitted picture does not reach, from its pose and field alone: what a head
    turn leaves for the backdrop or for black. Both eyes, sampled every two hundredths of a tangent."""
    out = []
    for view, lens in zip(shown_views(record), record["views"]):
        f = [math.tan(math.radians(lens["fovDeg"][side])) for side in "lrud"]
        x, y = np.meshgrid(np.arange(f[0], f[1], .02), np.arange(f[3], f[2], .02))
        ray = np.stack([x, y, -np.ones_like(x)], -1) @ matrix(record["head"]["quat"]).T @ matrix(view["orientation"])
        u, v = ray[..., 0] / -ray[..., 2], ray[..., 1] / -ray[..., 2]
        left, right, up, down = (math.tan(value) for value in view["fovRadians"])
        out.append(100 * (1 - ((ray[..., 2] < 0) & (u >= left) & (u <= right) & (v >= down) & (v <= up)).mean()))
    return sum(out) / len(out)


def matrix(q):
    x, y, z, w = q
    return np.array([[1 - 2 * (y * y + z * z), 2 * (x * y - z * w), 2 * (x * z + y * w)],
                     [2 * (x * y + z * w), 1 - 2 * (x * x + z * z), 2 * (y * z - x * w)],
                     [2 * (x * z - y * w), 2 * (y * z + x * w), 1 - 2 * (x * x + y * y)]])


def black(stem):
    """Percent of both eyes that is black, as the player would see it."""
    return float(np.mean([100 * (picture(stem, eye).max(-1) < 4).mean() for eye in ("left", "right")]))


def age(burst, skip=10, most=200):
    """How many ms the head of the shown pictures lies behind the headset's: the shift that brings the two curves closest. OFXR
    gives a frame that it makes a pose between two real ones, so a search for the very same pose would find only some."""
    times = np.array([record["displayTimeNs"] / 1e6 for record, _ in burst])
    heads = np.array([yaw(record["head"]["quat"]) for record, _ in burst])
    drawn = np.array([yaw(shown_views(record)[0]["orientation"]) for record, _ in burst])
    best = None
    for shift in range(most):
        there = np.arange(len(burst)) >= skip
        there &= times - shift >= times[min(2, len(times) - 1)]  # not from before the pictures were asked for, when the head jumped
        if there.sum() >= 6:
            off = float(np.abs(np.interp(times[there] - shift, times, heads) - drawn[there]).mean())
            best = min(best or (off, shift), (off, shift))
    return best and {"ms": best[1], "left_deg": round(best[0], 2)}


def turn(burst, skip=10):
    """How old the head of the picture is while it turns, and what that leaves bare. The first refreshes are left out: asking for
    pictures holds the commands up for a moment, and the head then jumps."""
    behind = [abs(yaw(record["head"]["quat"]) - yaw(shown_views(record)[0]["orientation"])) for record, _ in burst[skip:]]
    return {"head": age(burst, skip), "behind_deg": spread(behind), "bare_percent": spread([bare(record) for record, _ in burst[skip:]]),
            "black_percent": spread([black(stem) for _, stem in burst[skip:]]),
            "poses": len({tuple(shown_views(record)[0]["orientation"]) for record, _ in burst}), "of": len(burst)}


def spread(values):
    values = [float(value) for value in values]
    return [round(float(np.mean(values)), 2), round(max(values), 2)] if values else None


def steps(burst):
    """How much each picture differs from the one before, both eyes, for a head that stands still."""
    whole = [np.concatenate([picture(stem, "left"), picture(stem, "right")], 1) for _, stem in burst]
    moved = [float(np.abs(a - b).mean()) for a, b in zip(whole, whole[1:])]
    times = [record["displayTimeNs"] / 1e6 for record, _ in burst]
    waits = [b - a for a, b in zip(times, times[1:])]
    return {"new_of": [sum(value > SAME for value in moved), len(moved)], "moved": [round(value, 2) for value in moved],
            "uneven": round(float(np.std(moved) / max(np.mean(moved), 1e-6)), 2), "refresh_ms": [round(min(waits), 1), round(max(waits), 1)]}


def answer(burst):
    """Ms from the first picture shown for the hand's new place until the picture itself is half and wholly there, for the way
    out and the way back. The hand is what changes: the picture is laid between the settled ones before and after."""
    places = [tuple(round(value, 3) for value in record["handR"]["grip"]) for record, _ in burst]
    changes = [index for index in range(1, len(places)) if places[index] != places[index - 1]]
    out = []
    for number, index in enumerate(changes):
        end = changes[number + 1] if number + 1 < len(changes) else len(burst)
        if index < 2 or end - index < 6:
            continue
        before, after = picture(burst[index - 1][1]), picture(burst[end - 1][1])
        change = after - before
        where = np.abs(change).max(-1) > 40
        if where.sum() < 200:
            continue
        there = [float((np.sign(change[where]) * (picture(burst[i][1]) - before)[where]).sum() / np.abs(change[where]).sum()) for i in range(index, end)]
        zero = burst[index][0]["displayTimeNs"]
        at = lambda share: next(((burst[index + i][0]["displayTimeNs"] - zero) / 1e6 for i, value in enumerate(there) if value >= share), None)
        out.append({"half_ms": at(.5), "whole_ms": at(.9), "there": [round(value, 2) for value in there]})
    return out


def reach(burst):
    """Of a hand that comes in from the side and stops: how late its picture is and how far past its place it goes. Its fingers are looked
    for in every picture as they are in the last one. `to_go` and `past` are in thousandths of the picture's width, `mean_ms` is the time
    from where the hand itself arrives until its picture has 50 of them to go, about 5 cm: below 0 if it is there before."""
    places, times = [record["handR"]["grip"][0] for record, _ in burst], [record["displayTimeNs"] / 1e6 for record, _ in burst]
    arrives = next(index for index in range(len(places)) if all(abs(value - places[-1]) < 1e-3 for value in places[index:]))
    pictures = [grey(picture(stem, "left"))[::2] for _, stem in burst]
    (height, width), last = pictures[-1].shape, pictures[-1]
    rows, left, right = slice(round(.57 * height), round(.77 * height)), round(.7 * width), round(.905 * width)
    hand, ways = last[rows, left:right], range(-round(.08 * width), width - right)
    to_go = [min((float(np.abs(one[rows, left + way:right + way] - hand).mean()), way) for way in ways)[1] * 1000 / width for one in pictures]
    near = next((index for index in range(1, len(to_go)) if to_go[index] <= 50 < to_go[index - 1] and max(to_go[index:]) <= 50), 0)
    if arrives < 2 or not near:
        return None
    step = (to_go[near - 1] - 50) / (to_go[near - 1] - to_go[near])
    seen = times[near - 1] + step * (times[near] - times[near - 1])
    return {"mean_ms": round(seen - times[arrives], 1), "past": round(-min(to_go[near:])), "to_go": [round(value) for value in to_go]}


def grey(a):
    return a.max(-1)


def edges(a):
    """Where the true picture has an outline: a step of more than 24 to a neighbour two pixels away, made three wide."""
    g = grey(a)
    e = np.zeros(g.shape, bool)
    e[2:-2, 2:-2] = (np.abs(g[2:-2, 4:] - g[2:-2, :-4]) > 24) | (np.abs(g[4:, 2:-2] - g[:-4, 2:-2]) > 24)
    out = e.copy()
    out[:, 1:] |= e[:, :-1]
    out[:, :-1] |= e[:, 1:]
    out[1:] |= e[:-1]
    out[:-1] |= e[1:]
    return out


def wrong(made, true, rim=48):
    """Percent of pixels more than 30 off, over all, at outlines, away from them and in the sky's third; and the mean step."""
    off = np.abs(made - true).max(-1)[rim:-rim, rim:-rim]
    at = edges(true)[rim:-rim, rim:-rim]
    share = lambda where: round(float(100 * (off[where] > 30).mean()), 2) if where.any() else None
    return {"all": share(np.ones_like(at)), "edges": share(at), "flat": share(~at), "top": round(float(100 * (off[:off.shape[0] // 3] > 30).mean()), 2),
            "mean": round(float(off.mean()), 2)}


def truths(folder, name):
    """Each picture of a move against what the game draws from the same place at rest. `noise`: the same place at rest twice.
    `flat`: left out, because the headset showed the flat screen in one of the two."""
    burst, out, flat = frames(folder, name), [], 0
    still = [frames(folder, f"{name}-true{number}") for number in range(len(burst) + 1)]
    still = [row[0] for row in still if row]
    if len(still) < 2:
        return None
    for (record, stem), (at_rest, true) in zip(burst, still[:-1]):
        if not (shown_views(record) and shown_views(at_rest)):
            flat += 1
            continue
        rows = [wrong(picture(stem, eye), picture(true, eye)) for eye in ("left", "right")]
        out.append(both(rows) | {"pose": round(yaw(shown_views(record)[0]["orientation"]), 3)})
    twice = shown_views(still[-1][0]) and shown_views(still[0][0])
    noise = both([wrong(picture(still[-1][1], eye), picture(still[0][1], eye)) for eye in ("left", "right")]) if twice else None
    return {"pictures": out, "noise": noise, "flat": flat}


def averages(rows):
    """Of all moves of one visit, weighed by their time."""
    took = sum(row["seconds"] for row in rows.values())
    whole = lambda key: round(sum((row[key] or 0) * row["seconds"] for row in rows.values()) / took, 1)
    count = lambda key: sum(row["changed"].get(key, 0) for row in rows.values())
    own = any(row["own"] for row in rows.values())
    old = count("frames_repeated") / max(1, count("frames")) if own else 0
    return {"new_per_s": round(whole("submitted_per_s") * (1 - old), 1), "sent_per_s": whole("submitted_per_s"), "old_percent": round(100 * old, 2),
            "pairs_per_s": whole("pairs_per_s"), "longest_ms": max(row["longest_ms"] for row in rows.values()),
            "seconds": round(took, 1),
            # A made picture counts as new like a drawn one, so what stands behind them belongs beside the rate.
            "made_per_pair": round(count("own_made") / max(1, count("pairs")), 2) if own else None,
            "drawn_percent": round(100 * count("own_plain") / max(1, count("frames")), 1) if own else None,
            "pair_age_ms": round(count("present_to_copy_us") / 1000 / count("measured_pairs"), 1) if count("measured_pairs") else None,
            "card_percent": whole("card_percent"), "card_mb": whole("card_mb"), "watts": whole("card_watts"),
            "compilers": max(row.get("compilers") or 0 for row in rows.values())}


def both(rows):
    """The mean of the two eyes, key by key. A picture without an outline has no share of wrong ones there."""
    return {key: round(sum(found) / len(found), 2) if (found := [row[key] for row in rows if row[key] is not None]) else None for key in rows[0]}


def read(folder):
    """{"visits": {name: averages}, "rows": all moves, "builds": {name: what its pictures say}}."""
    folder = Path(folder)
    facts = json.loads((folder / "result.json").read_text(encoding="utf-8"))
    rows = facts.get("numbers", facts).get("rows", {})
    parts, moves = {}, ("still", "turn", "fast", "looks", "hands", "stick right", "stick left", "walk", "back")
    for name, row in rows.items():
        move = next(one for one in moves if name.endswith(one))
        parts.setdefault(name.removesuffix(move).strip(), {})[move] = row
    out = {"rows": rows, "visits": {name: averages(part) for name, part in parts.items()}, "builds": {}}
    for label in sorted({path.name.split("arms_")[0].removeprefix("vs-") for path in folder.glob("vs-*arms_*.json")}):
        of = lambda name: frames(folder, label + name)
        seen = out["builds"][label.strip("-")] = {name: turn(burst) for name in ("turn", "fast", "reverse", "looks") if (burst := of(name))}
        seen["arms"] = steps(of("arms"))
        seen["answers"] = [one for name in ("step1", "step2", "step3") if (burst := of(name)) for one in answer(burst)]
        seen["truths"] = {name: row for name in ("turnfull", "leanfull") if (row := truths(folder, label + name))}
    return out


def show(folder):
    out = read(folder)
    for name, row in out["rows"].items():
        changed = row.get("changed", {})
        print(f"  {name:16} sent {row['submitted_per_s']}/s pairs {row['pairs_per_s']} longest {row['longest_ms']} ms "
              f"card {row['card_percent']}% {row['card_mb']} MB {row['card_watts']} W old {changed.get('frames_repeated', 0)}")
    for name, row in out["visits"].items():
        print(f"  ALL {name:12} {row}")
    for name, seen in out["builds"].items():
        print(f"  PICTURES {name}")
        for key in ("turn", "fast", "reverse", "looks", "arms"):
            print(f"    {key:9} {seen.get(key)}")
        for row in seen["answers"]:
            print("    hand answers", row)
        for key, row in seen["truths"].items():
            print(f"    {key} noise {row['noise']} left out {row['flat']}")
            for one in row["pictures"]:
                print("       ", one)
    return out


if __name__ == "__main__":
    for place in sys.argv[1:]:
        print(place)
        show(place)
