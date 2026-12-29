"""What one compositor picture says of the pose and lenses it was drawn with, against those it was shown at."""
import math


def _views(record):
    drawn, shown = record.get("submittedProjectionViews") or [], record.get("views") or []
    return (drawn, shown) if len(drawn) == len(shown) == 2 else (None, None)


def uncovered(record):
    """Whether nothing stands over the eyes' picture. Its own soft continuation may stand behind it, opaque and first."""
    count, layers = record.get("layerCount"), record.get("layers") or []
    return count == 1 or (count == 2 == len(layers) and [layer.get("type") for layer in layers] == ["quad", "projection"]
                          and layers[0].get("layerFlags") == 0)


def drawn_pose(record):
    """The point between the two submitted eyes and their common orientation, or None."""
    drawn, _ = _views(record)
    if not drawn or math.dist(drawn[0]["orientation"], drawn[1]["orientation"]) > .0001:
        return None
    return [(a + b) / 2 for a, b in zip(drawn[0]["position"], drawn[1]["position"])], drawn[0]["orientation"]


def degrees_between(a, b):
    dot = abs(sum(x * y for x, y in zip(a, b)))
    return math.degrees(2 * math.acos(min(1, dot / (math.hypot(*a) * math.hypot(*b)))))


def equal_lenses(record):
    """Whether both eyes were shown through the same lens, as wide to the left as to the right."""
    _, shown = _views(record)
    if not shown:
        return False
    edges = [abs(view["fovDeg"][side]) for view in shown for side in ("l", "r")]
    return max(edges) - min(edges) < .1 and all(
        abs(shown[0]["fovDeg"][side] - shown[1]["fovDeg"][side]) < .1 for side in ("u", "d"))


def _unit_quaternion(q):
    length = math.hypot(*q)
    if not .99 <= length <= 1.01:
        raise ValueError("invalid view orientation")
    return tuple(component / length for component in q)


def _rotate(q, vector):
    x, y, z, w = q
    a, b, c = vector
    u, v, t = 2 * (y*c - z*b), 2 * (z*a - x*c), 2 * (x*b - y*a)
    return a + w*u + y*t - z*v, b + w*v + z*u - x*t, c + w*t + x*v - y*u


def _corner_clearance(drawn, shown, current):
    left, right, up, down = map(math.radians, (shown["fovDeg"][side] for side in ("l", "r", "u", "d")))
    bounds = drawn["fovRadians"]
    for l, r, u, d in ((left, right, up, down), bounds):
        if not (-math.pi / 2 < l < 0 < r < math.pi / 2 and -math.pi / 2 < d < 0 < u < math.pi / 2):
            raise ValueError("invalid view frustum")
    x, y, z, w = _unit_quaternion(drawn["orientation"])
    inverse = -x, -y, -z, w
    edge = math.inf
    for horizontal in (left, right):
        for vertical in (down, up):
            x, y, z = _rotate(inverse, _rotate(current, (math.tan(horizontal), math.tan(vertical), -1)))
            if z >= 0:
                return -90.
            yaw, pitch = math.atan2(x, -z), math.atan2(y, -z)
            l, r, u, d = bounds
            edge = min(edge, yaw - l, r - yaw, pitch - d, u - pitch)
    return math.degrees(edge)


def turn_cover(record):
    """Report rotated corner clearance against the drawn lens. A negative clearance exposes an edge."""
    drawn, shown = _views(record)
    if not drawn:
        return None
    try:
        head = _unit_quaternion(record["head"]["quat"])
        look = max(degrees_between(head, eye["orientation"]) for eye in drawn)
        beyond = [side for eye, view in zip(drawn, shown) for side in (
            view["fovDeg"]["l"] - math.degrees(eye["fovRadians"][0]),
            math.degrees(eye["fovRadians"][1]) - view["fovDeg"]["r"])]
        clearance = min(_corner_clearance(eye, view, head) for eye, view in zip(drawn, shown))
    except (ValueError, TypeError, KeyError, IndexError, ZeroDivisionError):
        return None
    return {"lag_deg": round(look, 3), "margin_deg": round(min(beyond), 3), "clearance_deg": round(clearance, 3)}
