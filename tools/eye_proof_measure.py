"""Read the two actual eyes immediately before and after the pixel-matched copy."""
import argparse
import json
import math
from pathlib import Path

import numpy as np
from PIL import Image

# Archived slope-2 crest landmarks in the simulator's 2064 by 2208 export.
RIDGE = {"ridge_left": ((668, 1182, 96, 66), (305, 1182, 96, 66)),
         "ridge_right": ((1244, 1244, 96, 66), (881, 1244, 96, 66))}
RGBA = {28, 29, 87, 91}
HALF = 10
PQ = 24
LUMA = np.array([.2126, .7152, .0722])


def need(condition, reason):
    if not condition:
        raise ValueError(reason)


def load(path):
    return json.loads(path.read_bytes())


def positive(value):
    return type(value) is int and value > 0


def matrix(q):
    q = np.asarray(q, dtype=float)
    need(q.shape == (4,) and np.isfinite(q).all() and abs(np.linalg.norm(q) - 1) < .002, "invalid projection rotation")
    x, y, z, w = q / np.linalg.norm(q)
    return np.array([[1 - 2*(y*y + z*z), 2*(x*y - z*w), 2*(x*z + y*w)],
                     [2*(x*y + z*w), 1 - 2*(x*x + z*z), 2*(y*z - x*w)],
                     [2*(x*z - y*w), 2*(y*z + x*w), 1 - 2*(x*x + y*y)]])


def angle(a, b):
    return math.degrees(math.acos(np.clip((np.trace(a.T @ b) - 1) / 2, -1, 1)))


def lens(eye):
    field = np.asarray(eye["fov"], dtype=float)
    pos = np.asarray(eye["position"], dtype=float)
    need(field.shape == (4,) and np.isfinite(field).all() and np.max(abs(field)) < math.pi/2
         and field[0] < field[1] and field[2] < field[3]
         and pos.shape == (3,) and np.isfinite(pos).all(), "invalid projection lens or position")
    return pos, matrix(eye["orientation"]), np.tan(field)


def bundle(folder, pid=None, run=None, motion=None):
    doc = load(folder / "capture.json")
    need(doc.get("schema") == 1 and doc.get("stage") == "same_list_eye_copy" and
         positive(doc.get("pid")) and positive(doc.get("run")) and (pid is None or doc["pid"] == pid)
         and (run is None or doc["run"] == run), "wrong process, run or eye copy stage")
    frames = doc["frames"]
    need(len(frames) == 3, "expected three fresh eye pairs")
    fields = ("id", "publication", "serial", "lease", "source_display", "display", "present")
    invariant = ("lease", "epoch", "extent", "crop", "source_format", "target_format", "decode", "detail")
    profile = tuple(frames[0][k] for k in invariant)
    previous = None
    orientations, positions, separations = [], [], []
    for row in frames:
        need(all(positive(row.get(k)) for k in fields) and type(row["epoch"]) is int and row["epoch"] >= 0
             and row["source_display"] <= row["display"] and row["file"] == f'{row["id"]}.raw'
             and tuple(row[k] for k in invariant) == profile, "changed identity, copy profile or tracking epoch")
        w, h = row["extent"]
        need(positive(w) and positive(h) and w <= 4096 and 32 <= h <= 4096 and
             row["crop"] == [0, h*42//100, w, h*69//100-h*42//100], "wrong eye crop geometry")
        need(row["source_format"] == PQ and row["decode"] == 2 and row["detail"] == 65 and
             row["target_format"] in RGBA | {HALF}, "expected the 65% detail PQ path and a known eye storage format")
        n = 2 * w * row["crop"][3] * (4 + (8 if row["target_format"] == HALF else 4))
        need(n <= 32*1024**2 and (folder / row["file"]).stat().st_size == n, "incomplete or oversized private planes")
        need(len(row["eyes"]) == 2, "expected two projected lenses")
        l, r = (lens(eye) for eye in row["eyes"])
        local = l[1].T @ (r[0] - l[0])
        need(.04 <= local[0] <= .085 and np.linalg.norm(local[1:]) < .003 and angle(l[1], r[1]) < .1,
             "crossed eyes or incompatible tracked lenses")
        orientations.append(l[1])
        positions.append((l[0]+r[0])*.5)
        separations.append(float(local[0]))
        if previous:
            need(row["publication"] == previous["publication"] + 1 and
                 all(row[k] > previous[k] for k in ("id", "serial", "source_display", "display", "present")),
                 "missing, repeated or backwards picture")
        previous = row
    step = [angle(a, b) for a, b in zip(orientations, orientations[1:])]
    drift = max(np.linalg.norm(p-positions[0]) for p in positions)
    need(max(separations) - min(separations) < .0002, "eye separation changed across the burst")
    if motion is not None:
        need(drift < .003 and (all(.1 <= x <= 2 for x in step) if motion else max(step) < .08),
             "captured head path did not match the intended stationary or turning block")
    if motion:
        azimuth = [math.degrees(math.atan2(m[0, 2], m[2, 2])) for m in orientations]
        signed_step = [math.remainder(b-a, 360) for a, b in zip(azimuth, azimuth[1:])]
        speeds = [abs(turn)*1e9/(b["source_display"]-a["source_display"])
                  for turn, a, b in zip(signed_step, frames, frames[1:])]
        need(signed_step[0]*signed_step[1] > 0 and all(abs(abs(x)-y) < .05 for x, y in zip(signed_step, step)) and
             all(8 <= speed <= 25 for speed in speeds), "unexpected direction or rate for the horizontal pan")
    return doc, step


def encode_srgb(linear):
    linear = np.clip(linear, 0, 1)
    return np.where(linear <= .0031308, 12.92*linear, 1.055*np.power(linear, 1/2.4)-.055)


def unpack_pq(pq):
    return np.stack((pq & 1023, (pq >> 10) & 1023, (pq >> 20) & 1023), axis=-1) / 1023


def pq_to_sdr(rgb):
    # Match the PQ EOTF and Rec.709 roll-off before the GPU target's storage transfer.
    k = np.power(rgb, 32/2523)
    nits = 10000 * np.power(np.maximum(k - 3424/4096, 0) / (2413/128 - (2392/128)*k), 16384/2610)
    linear = nits / 203
    light = linear @ np.array([.2627, .678, .0593])
    mapped = np.where(light <= .75, light, 1 - .25 / (1 + (light - .75)/.25))
    t = np.clip((mapped - .58)/(.75 - .58), 0, 1)
    mapped *= 1 - .18*t*t*(3 - 2*t)*(1-mapped)
    conversion = np.array([[1.660491, -.587641, -.072850], [-.124550, 1.132900, -.008349],
                           [-.018151, -.100579, 1.118730]])
    sdr = (linear @ conversion.T) * (mapped / np.maximum(light, .000001))[:, :, None]
    low, high = sdr.min(axis=-1), sdr.max(axis=-1)
    lower = np.where(low < 0, mapped/np.maximum(mapped-low, .000001), 1)
    upper = np.where(high > 1, (1-mapped)/np.maximum(high-mapped, .000001), 1)
    sdr = mapped[:, :, None] + (sdr - mapped[:, :, None])*np.minimum(lower, upper)[:, :, None]
    return np.clip(sdr, 0, 1)


def target_codes(linear, fmt):
    if fmt == HALF:
        return 255*encode_srgb(linear.astype(np.float16).astype(float))
    if fmt in (28, 87):
        return 255*encode_srgb(np.rint(255*linear)/255)
    return np.rint(255*encode_srgb(linear))


def detail_pq(crop, percent):
    """The shader uses the centre and four PQ-domain neighbours, before linearising."""
    luma = crop @ np.array([.25, .625, .125])
    center_luma = luma[1:-1, 1:-1]
    center = crop[1:-1, 1:-1]
    taps = np.stack((luma[1:-1, :-2], luma[1:-1, 2:], luma[:-2, 1:-1], luma[2:, 1:-1]))
    low = np.minimum(center_luma, taps.min(axis=0))
    high = np.maximum(center_luma, taps.max(axis=0))
    contrast = high - low
    strength = np.clip((.07-contrast)*(1.5/.07), 0, 1)*np.clip(contrast*200, 0, 1)
    strength *= np.clip((center_luma-.025)*10, 0, 1)*np.clip((.995-center_luma)*10, 0, 1)
    delta = (center_luma-taps.mean(axis=0))*(.36*percent/65)*strength
    multiplier = 1 + np.clip(delta, -.007, .007)/np.maximum(center_luma, .05)
    return np.clip(center*np.minimum(multiplier, 1/np.maximum(center.max(axis=-1), .0001))[:, :, None], 0, 1)


def color_error(observed, simulated):
    error = abs(observed - simulated)
    return dict(mae=float(error.mean()), p95=float(np.quantile(error, .95)), max=float(error.max()),
                above_one=float(np.mean(error > 1.00001)))


def planes(folder, row, eye):
    _, _, w, h = row["crop"]
    n = w*h
    file = folder / row["file"]
    source = np.memmap(file, "<u4", "r", offset=4*n*eye, shape=(h, w))
    fmt = row["target_format"]
    item = 8 if fmt == HALF else 4
    answer = np.memmap(file, "<f2" if fmt == HALF else "u1", "r", offset=8*n+item*n*eye, shape=(h, w, 4))
    rgb = np.array(answer[:, :, (2, 1, 0) if fmt in (87, 91) else (0, 1, 2)], dtype=float)
    need(np.isfinite(rgb).all(), "nonfinite copied eye pixels")
    rgb = 255*encode_srgb(rgb if fmt == HALF else rgb/255) if fmt in (HALF, 28, 87) else rgb
    return source, rgb


def expected_box(anchor, eye, row, box):
    """Project the archived compositor rays into the actual submitted lens."""
    aw, ah = anchor["width"], anchor["height"]
    field = anchor["views"][eye]["fovDeg"]
    left, right, down, up = np.tan(np.radians([field[k] for k in ("l", "r", "d", "u")]))
    x, y, w, h = box
    u, v = np.array([[x, y], [x+w, y], [x, y+h], [x+w, y+h]]).T
    rays = np.stack([left+u/aw*(right-left), up-v/ah*(up-down), -np.ones(4)], axis=-1)
    _, local, f = lens(row["eyes"][eye])
    rays = rays @ matrix(anchor["head"]["quat"]).T @ local
    need(np.all(rays[:, 2] < 0), "anchor is outside the live eye")
    u, v = (rays[:, :2]/-rays[:, 2, None]).T
    rw, rh = row["extent"]
    u = (u-f[0])*rw/(f[1]-f[0])
    v = (f[3]-v)*rh/(f[3]-f[2]) - row["crop"][1]
    x1, x2, y1, y2 = map(round, (min(u), max(u), min(v), max(v)))
    return x1, y1, x2-x1, y2-y1


def locate(image, template, position):
    x, y = position
    h, w = template.shape
    ref = template[::2, ::2]
    ref = ref - ref.mean()
    den = np.linalg.norm(ref)
    need(den > 0, "no material texture in the anchor")
    matches = []
    for dy in range(-14, 15, 2):
        for dx in range(-14, 15, 2):
            u, v = x+dx, y+dy
            if 0 <= u <= image.shape[1]-w and 0 <= v <= image.shape[0]-h:
                seen = image[v:v+h:2, u:u+w:2]
                seen = seen - seen.mean()
                matches.append((float(np.sum(ref*seen)/max(.0001, den*np.linalg.norm(seen))), u, v))
    need(matches, "projected material is outside the recorded band")
    q, u, v = max(matches)
    need(q >= .90, f"material correspondence is too weak ({q:.3f})")
    return q, u, v


def crossing(lines, level):
    found = lines >= level
    index = np.argmax(found, 1).clip(1)
    row = np.arange(len(lines))
    low, high = lines[row, index-1], lines[row, index]
    valid = found.any(1) & ~found[:, 0] & (high > low)
    return index-1 + (np.ravel(level)-low)/np.maximum(high-low, .00001), valid


def contour(lines, sign, sensitivity):
    base = lines[:, :3].mean(1)
    contrast = (lines[:, -3:].mean(1)-base)*sign
    norm = (lines-base[:, None])*sign[:, None]/np.maximum(contrast[:, None], 1)
    lo, valid_lo = crossing(norm, .1)
    hi, valid_hi = crossing(norm, .9)
    width = hi-lo
    halo = np.maximum(0, np.maximum(-norm.min(1), norm.max(1)-1))
    whole = (width, halo, valid_lo & valid_hi & (contrast >= 8) & (width > 0) & (width < 10))
    if not sensitivity:
        return whole, None
    # Half a code in a sample and half a code in its plateau reference give a one-code crossing uncertainty.
    eps = 1/np.maximum(contrast[:, None], 1)
    early_low, a = crossing(norm, .1 - eps)
    late_low, b = crossing(norm, .1 + eps)
    early_high, c = crossing(norm, .9 - eps)
    late_high, d = crossing(norm, .9 + eps)
    low_center, e = crossing(norm, .2)
    high_center, f = crossing(norm, .8)
    return whole, (early_high-late_low, late_high-early_low, high_center-low_center, a & b & c & d & e & f)


def widths(before, after, sensitivity=False):
    """Pick supports from the reference only and score both original eye grids."""
    all_widths = []
    intervals = []
    candidates = kept = lost = 0
    for a, b in ((before, after), (before.T, after.T)):
        if min(a.shape) < 15:
            continue
        y, x = np.mgrid[7:a.shape[0]-7:2, 7:a.shape[1]-7:2].reshape(2, -1)
        x = x[:, None] + np.arange(-6, 7)
        y = y[:, None]
        a, b = a[y, x], b[y, x]
        plateau = a[:, -3:].mean(1) - a[:, :3].mean(1)
        strength = abs(plateau)
        supports = ((strength >= 12) & (np.ptp(a[:, :3], 1) < .3*strength) &
                    (np.ptp(a[:, -3:], 1) < .3*strength) & (abs(np.diff(a)).sum(1) <= 1.55*strength) &
                    (abs(np.diff(a)).argmax(1) >= 3) & (abs(np.diff(a)).argmax(1) <= 8))
        candidates += int(supports.sum())
        sign = np.sign(plateau[supports])
        (w0, h0, v0), pre = contour(a[supports], sign, sensitivity)
        (w1, h1, v1), post = contour(b[supports], sign, sensitivity)
        good = v0 & v1
        kept += int(good.sum())
        lost += int((v0 & ~v1).sum())
        all_widths.extend(np.stack((w0[good], w1[good], h0[good], h1[good]), axis=-1))
        if sensitivity:
            comparable = good & pre[3] & post[3]
            intervals.extend(np.stack(((post[0]-pre[1])[comparable], (post[1]-pre[0])[comparable],
                                       (post[2]-pre[2])[comparable]), axis=-1))
    result = dict(candidates=candidates, retained=kept, lost_after=lost)
    if kept >= 6:
        w0, w1, h0, h1 = np.asarray(all_widths).T
        width_delta = w1-w0
        result.update(width_px=[float(np.median(w0)), float(np.median(w1))],
                      width_change_px=float(np.median(width_delta)),
                      width_change_p05_p95_px=np.quantile(width_delta, [.05, .95]).tolist(),
                      halo_fraction_p95=[float(np.quantile(h0, .95)), float(np.quantile(h1, .95))],
                      halo_change_p05_p95=np.quantile(h1-h0, [.05, .95]).tolist())
    if sensitivity and intervals:
        low, high, middle = np.asarray(intervals).T
        result.update(sensitivity_support=int(len(low)), widened_beyond_code_uncertainty=int((low > 0).sum()),
                      narrowed_beyond_code_uncertainty=int((high < 0).sum()),
                      central_width_change_p50_px=float(np.median(middle)),
                      central_width_change_p95_px=float(np.quantile(middle, .95)))
    return result


def verify_trial(trial, anchor_file):
    current = load(trial / "result.json")
    anchor = load(anchor_file.parent / "result.json")
    for record, name in ((current, "eyecopy"), (anchor, "clarityextent")):
        need(record["trial"] == name and record["outcome"] == "passed" and not record.get("cleanup") and
             not record.get("also") and record["context"]["scene"] == "slope-2", "the named slope-2 trial did not pass")
    for name in ("scene_sha256", "graphics_sha256"):
        value = current["context"].get(name)
        need(isinstance(value, str) and len(value) == 64 and value == anchor["context"].get(name),
             "the archive uses a different scene or graphics profile")
    need(any(row["name"] == anchor_file.stem for row in anchor["numbers"]["clarity"]),
         "the static anchor is absent from its trial's capture records")
    records = current["numbers"]["eye_copy"]
    bursts = {}
    for phase in ("still", "pan"):
        claim = records[phase]
        pid = bursts["still"][0]["pid"] if phase == "pan" else None
        doc, steps = bundle(trial / "eye-copy" / phase, pid=pid, run=claim["run"], motion=phase == "pan")
        need(claim["ids"] == [r["id"] for r in doc["frames"]] and claim["extent"] == doc["frames"][0]["extent"],
             "the private pack does not match the trial's recorded pictures")
        bursts[phase] = doc, steps
    still, pan = (bursts[phase][0] for phase in ("still", "pan"))
    a, b = still["frames"][-1], pan["frames"][0]
    need(still["run"] < pan["run"] and all(a[k] < b[k] for k in ("publication", "id", "present", "display"))
         and all(a[k] == b[k] for k in ("lease", "epoch", "extent", "detail", "decode", "target_format")),
         "the two bursts crossed a lifetime, order or eye copy profile")
    return bursts


def assess(folder, anchor_file, doc, step):
    anchor = load(anchor_file)
    need((anchor["width"], anchor["height"]) == (2064, 2208) and anchor["capturePoint"] == "post_compositor",
         "use the archived slope-2 reference export")
    templates = []
    for side in ("left", "right"):
        with Image.open(anchor_file.with_name(f"{anchor_file.stem}_{side}.png")) as image:
            need(image.size == (2064, 2208) and "srgb" in image.info, "invalid slope-2 anchor image")
            templates.append(np.asarray(image.convert("RGB"), dtype=float) @ LUMA)
    report = dict(yaw_independent_step_degrees=step, pictures=[])
    for item in doc["frames"]:
        result = dict(id=item["id"], serial=item["serial"], eyes=[])
        for eye in range(2):
            source, observed = planes(folder, item, eye)
            fmt = item["target_format"]
            linear = pq_to_sdr(unpack_pq(source))
            rounded = target_codes(linear, fmt)
            pre, post = rounded @ LUMA, observed @ LUMA
            measures = {}
            for region, boxes in RIDGE.items():
                box = boxes[eye]
                try:
                    x, y, w, h = expected_box(anchor, eye, item, box)
                    need(15 <= min(w, h) and max(w, h) <= 256, "degenerate projected material box")
                    ax, ay, aw, ah = box
                    tile = templates[eye][ay:ay+ah, ax:ax+aw]
                    template = np.asarray(Image.fromarray(tile.astype(np.float32)).resize((w, h), Image.Resampling.BILINEAR))
                    score, x, y = locate(pre, template, (x, y))
                    need(x > 0 and y > 0 and x+w < pre.shape[1] and y+h < pre.shape[0],
                         "no same-eye neighbour margin for the copy model")
                    area = np.s_[y:y+h, x:x+w]
                    padded = unpack_pq(source[y-1:y+h+1, x-1:x+w+1])
                    expected = target_codes(pq_to_sdr(detail_pq(padded, item["detail"])), fmt)
                    quant = widths(255*encode_srgb(linear[area]) @ LUMA, pre[area])
                    measures[region] = dict(anchor_correlation=score, box=[x, y+item["crop"][1], w, h],
                                            **widths(pre[area], post[area], sensitivity=True),
                                            storage_only=quant,
                                            modeled_detail=widths(pre[area], expected @ LUMA, sensitivity=True),
                                            modeled_color_error=color_error(observed[area], expected),
                                            tone_only_color_error=color_error(observed[area], rounded[area]))
                except ValueError as exc:
                    measures[region] = dict(issue=str(exc))
            result["eyes"].append(measures)
        report["pictures"].append(result)
    return report


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("trial", type=Path)
    parser.add_argument("anchor", type=Path, help="archived slope-2 extent60_0.json with both eye PNGs")
    options = parser.parse_args()
    try:
        bursts = verify_trial(options.trial, options.anchor)
        result = {block: assess(options.trial / "eye-copy" / block, options.anchor, *pack)
                  for block, pack in bursts.items()}
    except (OSError, KeyError, TypeError, IndexError, ValueError) as error:
        parser.exit(2, f"{error}\n")
    print(json.dumps(result, indent=2, allow_nan=False))


if __name__ == "__main__":
    main()
