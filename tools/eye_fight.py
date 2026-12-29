"""One timed bout. Only a fight the game confirms counts. Travel, loads and pictures are outside the clock.

DS2VR_TRIAL_ROUTE=camp ignores distant targets, nearest repeats the first approach of S113 #006.
DS2VR_TRIAL_FIRST=l or r chooses the first hand. With GLOVE=1 and nearest, FLASH=1 photographs only that punch.
DS2VR_TRIAL_FREE_HANDS=1 verifies empty hands between gestures and closes only the next fist.
DS2VR_TRIAL_CLOSE_GUARD=1 with FREE_HANDS and no glove test steps closer and checks again after a turn.
"""
import bisect
import itertools
import math
import os

import gpu_meter
import one_eye_share
import pair_arrivals
import stage as stages
from figures_way import row, toward
from foe_way import Hunt, NECK, turned
from human_ride import apart, heading
from human_melee import GUARD
from human_motion import Person
from one_eye_steady import measurements
from picture_forms import FIRST, FORMS, LENS

SEARCH, FIGHT = 335, 18  # seconds, including the walk up to the first opponent, then the fight alone
NEAR, REACH = 2.0, 1.1  # metres to start timing and to strike
READY = .80  # begin raising a free fist with room for the 30 cm recoil observed in 061724 #006
NOTICE = 25  # metres: fists status can list an enemy a kilometre away, on the opposite side of the player
TRACK = .10  # seconds between reads during a stroke; an approach step has its own two endpoints as well
MAX_BLIND = .35  # more than two .16 s steps cannot disappear between observations
NEXT_GUARD = 3.0  # one stroke and at most the two seconds allowed to get ready again


def bridge(points):
    """A corridor of close combat from confirmed guard to confirmed guard, even against different opponents.

    NEAR is both the maximum observed 3D distance to the closest opponent and the player's total path budget
    between guards. A step to follow a recoil fits; running after an enemy and returning to the same spot does not.
    """
    walked = far = gap = 0.
    reason = None
    recovered = False
    previous = None
    for p in points:
        if previous is not None:
            dt = p["time"] - previous["time"]
            gap = max(gap, dt)
            if not 0 <= dt <= MAX_BLIND: reason = reason or "unobserved interval"
        at, target = p["at"], p["target"]
        if any(not isinstance(v, (list, tuple)) or len(v) != 3
               or not all(isinstance(n, (int, float)) and math.isfinite(n) for n in v) for v in (at, target)):
            reason = reason or "missing position or opponent"
            break
        reach = math.dist(at, target)
        far = max(far, reach)
        recovered |= reach > REACH
        if reach > NEAR: reason = reason or "opponent outside melee"
        if previous is not None:
            step = math.dist(previous["at"], at)
            walked += step
            if step > REACH: reason = reason or "position jump"
            if walked > NEAR: reason = reason or "chase"
        previous = p
    elapsed = points[-1]["time"] - points[0]["time"] if points else 0.
    if not 0 < elapsed <= NEXT_GUARD or len(points) < 2: reason = reason or "guard gap"
    return dict(reason=reason, recovered=recovered, seconds=round(elapsed, 4), farthest_m=round(far, 3),
                walked_m=round(walked, 3), longest_gap_s=round(gap, 4), samples=len(points))


class Route(Hunt):
    def __init__(self, stage, person, mode):
        super().__init__(stage, person)
        self.mode = mode
        self.checkpoint, self.detour, self.last_side = None, 0, -70

    def around(self, at, distance):
        """Walk around a rock on the long approach. Never turn away to do that while trading blows."""
        now = self.stage.clock()
        if distance < 12:
            self.checkpoint, self.detour = None, 0
        elif self.checkpoint is None:
            self.checkpoint = (now, at)
        elif now - self.checkpoint[0] >= 2:
            stuck = math.dist(self.checkpoint[1], at) < 1.5
            self.checkpoint = (now, at)
            self.detour = 0
            if stuck:
                self.last_side = self.detour = -self.last_side
        return self.detour

    def somebody(self):
        target = super().somebody()
        if target and self.mode == "camp" and math.dist(row(self.stage)[20:23], target) > NOTICE:
            return None
        return target

    def position(self):
        stage = self.stage
        fists = stage.ask("fists", "status")
        vr = stage.ask("vr", "status")
        return dict(scene=stage.context.get("scene"), route=self.mode, at=[round(v, 2) for v in row(stage)[20:23]],
                    target=fists.get("nearest"), listed=fists.get("enemies"), in_reach=fists.get("in_reach"),
                    hurt=fists.get("hurt"), first_person=vr.get("first_person"), state=vr.get("state"),
                    action=(stage.ask("arms").get("held") or {}).get("action"))


class Watch:
    def __init__(self, stage):
        self.stage, self.seen, self.due, self.peak = stage, [], 0, 0
        self.began, self.way, self.targets, self.trail = stage.clock(), [], [], []
        self.ends = self.began + SEARCH
        self.points, self.tracking = [], False

    def pin(self, at, target, kind):
        self.points.append(dict(time=self.stage.clock() - self.began, at=at, target=target, kind=kind))
        return len(self.points) - 1

    def observe(self, kind):
        if self.tracking:
            self.pin(row(self.stage)[20:23], self.stage.ask("fists", "status").get("nearest"), kind)

    def __call__(self, _=0, force=False):
        now = self.stage.clock()
        if now >= self.ends: self.stage.unknown("time allowed to reach the fight ran out")
        if self.tracking and (not self.points or now - self.began - self.points[-1]["time"] >= TRACK):
            self.observe("sample")
        if now < self.due and not force: return
        self.due = now + .4
        used = gpu_meter.held(self.stage)
        self.peak = max(self.peak, used)
        if self.seen or force:
            self.seen.append(self.stage.ask("vr", "status") | {"time": self.stage.clock(), "card_mb": used})
        elif not self.trail or now - self.began - self.trail[-1]["time"] >= 2:
            path = row(self.stage)
            xyz = [round(v, 1) for v in path[20:23]]
            nearby = self.stage.ask("fists", "status")
            status = self.stage.ask("vr", "status")
            elapsed = round(self.stage.clock() - self.began, 3)
            self.trail.append(dict(time=elapsed, xyz=xyz, forward=[round(v, 3) for v in path[14:17]], card_mb=used,
                                   pairs=status.get("pairs"), made=status.get("own_made"), single=status.get("one_eye_single"),
                                   pulses=(status.get("display_pulses") or {}).get("new_every"), busy=status.get("card_busy_percent"),
                                   target=nearby.get("nearest"), listed=nearby.get("enemies")))
            if not self.way or elapsed - self.way[-1][0] >= 10:
                self.way.append([round(elapsed, 1), *xyz])
                self.targets.append([self.way[-1][0], nearby.get("enemies"), nearby.get("nearest")])


class Walker(Person):
    """Keep the card under observation even during a long walk or turn."""
    def __init__(self, stage, meter):
        super().__init__(stage, 7)
        self.meter = meter

    def act(self, seconds, **go):
        moving = any(go.get("walk", (0, 0)))
        if moving: self.meter.observe("step start")
        super().act(seconds, watch=self.meter, **go)
        if moving: self.meter.observe("step end")


def counts(data):
    all_ = data.get("all", {})
    return {key: all_.get(key, 0) for key in ("by_fist", "by_game", "lent")} | {"thrown": data.get("thrown", 0)}


def approach(stage, route, target, limit=REACH):
    frame = row(stage)
    at = frame[20:22]
    distance = math.dist(at, target[:2])
    if distance > limit:
        side = route.around(at, distance)
        if limit == READY:
            yaw = apart(heading(*frame[14:16]), toward(frame, target) + side)
            if abs(yaw) > NECK:
                # A previous step leaves the stick pushed. Stop it while turning, then
                # let the next iteration locate the opponent before taking another step.
                route.person.act(.2, walk=(0, 0), turn=(-math.copysign(1, yaw), 0))
                route.person.act(.3, turn=(0, 0))
                return distance
        else:
            yaw = route.face(target, side)
        route.person.act(.16, head=route.look(yaw), walk=(0, 1))
    return distance


def glove_delta(before, after):
    """Hits and effects count independently. The last damage is stale unless that side hit during this punch."""
    def delta(key):
        return [b - a for a, b in zip(before.get(key, []), after.get(key, []))]
    hits = delta("hits")
    damage = after.get("sphere_damage", [None, None])
    return dict(effects=delta("effects"), hits=hits, damage=[d if n > 0 else None for d, n in zip(damage, hits)])


def hand_sample(stage):
    arms = stage.ask("arms")
    held, cargo = arms.get("held") or {}, arms.get("cargo") or {}
    slots = stage.ask("arms", "cargo")
    pad = stage.ask("pad", "status")
    both = [cargo.get(side) or {} for side in ("left", "right")]
    return dict(tick=cargo.get("tick"), action=held.get("action"),
                holding=[held.get(side) for side in ("left", "right")],
                cargo=[held.get("cargo_" + side) for side in ("left", "right")],
                near=[hand.get("near") for hand in both],
                slots_empty=(slots.get("ok") is True and slots.get("left") == slots.get("right") == []),
                triggers=[pad.get("lt"), pad.get("rt")],
                taken=[hand.get("taken") for hand in both], put_down=[hand.get("put_down") for hand in both])


def released(hands):
    return (hands["action"] == 1 and hands["holding"] == hands["cargo"] == [False, False] and
            hands["slots_empty"] and hands["triggers"] == [0, 0])


def release_for_next(stage, person, hands):
    """Open in the same place so a piece can be put down without being thrown."""
    first = hands["before_open"] = hand_sample(stage)
    # A recoil can force another approach before the guard. Both grips stayed open.
    # Require a fresh, empty reading on each side of the usual stop and another at guard.
    stopping = hands.get("stopping")
    if (stopping and person.fist == {"l": (0, 0), "r": (0, 0)} and
            0 < hands["retry_tick"] < (stopping["tick"] or 0) < (first["tick"] or 0) and
            all(released(sample) and sample["near"] == [False, False] for sample in (stopping, first))):
        hands.update(kept_open=True, before_open=stopping, after_open=first, ready=first)
        return
    person.act(.18, fist_l=(0, 0), fist_r=(0, 0), walk=(0, 0))
    ends = stage.clock() + 1.8
    moved, last_tick = False, first["tick"] or 0
    while True:
        now = hands["after_open"] = hand_sample(stage)
        if released(now) and now["tick"] and now["tick"] > last_tick:
            if now["near"] == [False, False]:
                hands["ready"] = now
                return
            if not moved and any(value is True for value in now["near"]):
                moved, last_tick = True, now["tick"]
                direction = -.65 if now["near"][1] else .65
                hands["side_step"] = "left" if direction < 0 else "right"
                person.act(.20, walk=(direction, 0))
                person.act(.12, walk=(0, 0))
                continue
        if stage.clock() >= ends:
            stage.unknown("the hands did not become free of the cargo before the next punch")
        stage.pause(.08)


def prepare_guard(stage, watch, hands, when):
    """Re-read the live target before and after the thumb turn. A retry is part of the approach, never a hit."""
    pose = row(stage)
    status = stage.ask("fists", "status")
    at, target = pose[20:23], status.get("nearest")
    point = watch.pin(at, target, when)
    reach = math.dist(at, target) if target and len(target) == 3 else None
    if reach is not None and reach <= REACH and status.get("in_reach") is True:
        distance = math.dist(at[:2], target[:2])
        yaw = apart(heading(*pose[14:16]), toward(pose, target))
        if distance <= READY and (when == "ready" or abs(yaw) <= NECK):
            return target, distance, yaw
    hands["retry"] = dict(when=when, point=point, distance=reach, in_reach=status.get("in_reach"))
    return None


def strike(stage, route, who, side, glove, distance, flash=False, *, regrip=False, hands=None, watch=None, close_guard=False):
    """One quick reach from guard, with the head and both hands in the same heading."""
    sign, yaw = (1 if side == "r" else -1), route.face(who)
    if close_guard:
        ready = prepare_guard(stage, watch, hands, "turn")
        if not ready: return None
        who, distance, yaw = ready
    hand, other = route.person, "l" if side == "r" else "r"
    pose = {key: turned(GUARD[key], yaw) for key in ("l", "r")}
    head = (0, 1.7, 0, yaw, -23, 0)
    pressure = {key: ((1, 0) if key == side else (0, 0)) if regrip else (1, .92) for key in ("l", "r")}
    hand.act(.28, head=head, **pose, fist_l=pressure["l"], fist_r=pressure["r"], walk=(0, 0))
    if regrip:
        at_guard = hands["guard"] = hand_sample(stage)
        if (not released(at_guard) or at_guard["near"] != [False, False] or
                (at_guard["tick"] or 0) <= (hands.get("ready") or {}).get("tick", 0)):
            stage.unknown("the closed fist found cargo or no longer had a fresh free hand at guard")
    at = row(stage)[20:23] if not flash else None
    status = stage.ask("fists", "status")
    before = counts(status)
    target = status.get("nearest")
    reach = math.dist(at, target) if at and target and len(target) == 3 else None
    guard = watch.pin(at, target, "guard") if watch is not None else None
    if close_guard and not (status.get("in_reach") is True and reach is not None and reach <= REACH):
        hands["retry"] = dict(when="guard", point=guard, distance=reach, in_reach=status.get("in_reach"), counts=before)
        hand.act(.18, fist_l=(0, 0), fist_r=(0, 0), walk=(0, 0))
        return None
    evidence = {"before": stage.ask("fists", "glove")} if glove else {}
    out = hand.miss((.04 * sign, 1.43, -.66, *GUARD[side][3:]))
    def punch():
        hand.act(.21, **{side: turned(out, yaw), other: pose[other]})
    if flash:
        from glove_punch import capture
        capture(stage, "glove-first-" + side, punch)
    else:
        punch()
    gap, step = round(1000 * hand.gap, 1), round(100 * hand.step, 1)
    hand.act(.26, **pose)
    hand.act(.16)
    if glove:
        evidence["after"] = stage.ask("fists", "glove")
        evidence["glove"] = glove_delta(evidence["before"], evidence["after"])
    after = counts(stage.ask("fists", "status"))
    if hands is not None:
        hands["after_stroke"] = hand_sample(stage)
    delta = {k: v - before[k] for k, v in after.items()}
    evidence.update(guard_point=guard, guard_at=at, guard_target=target, guard_m=reach, in_reach=status.get("in_reach"),
                    listed=status.get("enemies"), hurt=status.get("hurt"), counts_before=before, counts_after=after)
    # A natural animation can land a blow of its own. Two hits in a single gesture still prove only one gesture.
    evidence["close"] = status.get("in_reach") is True and reach is not None and reach <= REACH
    evidence["confirmed"] = evidence["close"] and delta["thrown"] == 1 and delta["by_fist"] > 0
    return evidence | dict(side=side, target=who, gap_ms=gap, step_cm=step, distance=round(distance, 2)) | delta


def glove_check(stage, strikes):
    """After the timed fight, try the separate glove test only if there is evidence of its effect here."""
    def sign(stroke):
        before, after = (stroke[key].get("effects", []) for key in ("before", "after"))
        return len(before) == len(after) == 2 and any(b > a for a, b in zip(before, after))

    if not any(map(sign, strikes)):
        return stage.note(glove_check=dict(outcome="unknown", why="no glove effect during the fight"))
    stage.neutral()
    nearby = stage.ask("fists", "status")
    who = nearby.get("nearest")
    if not who or not nearby.get("in_reach", True) or math.dist(row(stage)[20:22], who[:2]) > REACH:
        return stage.note(glove_check=dict(outcome="unknown", why="no opponent left in reach"))
    if (stage.ask("arms").get("held") or {}).get("action") != 1:
        return stage.note(glove_check=dict(outcome="unknown", why="hands are busy after the fight"))
    import glove_punch
    gpu_meter.held(stage)
    try:
        glove_punch.run(stage)
    except stages.Unknown as error:
        stage.note(glove_check=dict(outcome="unknown", why=str(error)))
    except (stages.Failed, stages.Broken) as error:
        stage.note(glove_check=dict(outcome=error.outcome, why=str(error)))
        raise
    else:
        stage.note(glove_check=dict(outcome="passed"))
    gpu_meter.held(stage)


def load(seen):
    """Read the card's one-second samples after the approach has left them, plus the worst run of 30 consecutive pairs."""
    samples = [v for v in seen if v["time"] - seen[0]["time"] >= 1.2]
    memory = [v.get("game_memory") or {} for v in samples]

    def span(rows, key):
        values = [v[key] for v in rows if isinstance(v.get(key), (float, int)) and 0 <= v[key] <= 100]
        return [round(min(values), 2), round(max(values), 2)] if values else [None, None]

    first = seen[0]["pair_load"]["last_pair"]
    last = seen[-1]["pair_load"]["last_pair"]
    pairs = [p for p in pair_arrivals.join(seen) if p.number > first and p.since]
    longest = max((sum(p.since for p in pairs[i:i + 30]) for i in range(len(pairs) - 29)
                   if pairs[i + 29].number == pairs[i].number + 29), default=0)
    # Minimum count over complete sliding seconds (t, t+1s]. It can decrease only as a pair leaves on the left.
    complete = (len(pairs) == last - first and all(p.since > 0 and p.number == first+i+1 for i, p in enumerate(pairs))
                and all(b["pair_load"]["last_pair"] >= a["pair_load"]["last_pair"] for a, b in zip(seen, seen[1:])))
    times = [0, *itertools.accumulate(p.since for p in pairs)] if complete else [0]
    worst = min(((bisect.bisect_right(times, start+1_000_000) - i - 1, start)
                 for i, start in enumerate(times) if start + 1_000_000 <= times[-1]), default=(None, None))
    return dict(busy_percent=span(samples, "card_busy_percent"), game_percent=span(memory, "game_draws_percent"),
                others_percent=span(memory, "others_draw_percent"), peak_paging_percent=span(memory, "paging_percent")[1],
                worst_1s_pairs=worst[0], worst_1s_start_us=worst[1], complete=complete,
                since_us=[p.since for p in pairs], first_pair=first+1, last_pair=last,
                slowest_30_per_s=round(30e6 / longest, 2) if longest else None)


def check_picture(stage, form, seen, timing):
    """A name requested from the panel alone does not establish what reached the eyes."""
    if any(not v.get("first_person") or v.get("pair_limit_hz") != 30 or v.get("own_pace") != "the mod's"
           or v.get("sharpness_percent") != 0 or abs(v.get("eye_percent", 0)-80) >= 1
           or (v.get("eye_width"), v.get("eye_height")) != (1792, 2016) for v in seen):
        stage.unknown("the 30/90 first-person picture at fixed scale and filter changed")
    expected = {"sharp": "made", "whole": "made: the whole eye, 2688 x 3024",
                "one_eye": "made: what each eye is shown, 2688 x 3024"}[form]
    if any(v.get("own_middle") != expected for v in seen):
        stage.unknown("the active detail path changed")
    if any(not isinstance(v.get("own_middles"), int) for v in seen) or seen[-1]["own_middles"] <= seen[0]["own_middles"]:
        stage.unknown("no new detail during the bout")
    if form != "one_eye" and (timing["one_eye_single"] or timing["one_eye_made"]):
        stage.unknown("the wrong eyes were drawn")
    if not timing["load"]["complete"] or timing["load"]["worst_1s_pairs"] is None:
        stage.unknown("no complete timeline of real pairs")
    wall = seen[-1]["time"]-seen[0]["time"]
    if abs(timing["seconds"]-wall) > .15 or abs(timing["measured"]-timing["pairs"]) > 2:
        stage.unknown("incomplete or inconsistent pair clock")


def photograph(stage, route, side):
    """Keep capture cost entirely out of timed visits."""
    while who := route.somebody():
        distance = approach(stage, route, who)
        if distance > REACH: continue
        route.person.act(.05, walk=(0, 0))
        stage.note(glove_capture=strike(stage, route, who, side, True, distance, flash=True))
        stage.unknown("untimed first glove punch for inspection")
    stage.unknown("lost the opponent before the glove picture")


def fight(stage, route, watch, form, glove, order, *, free_hands=False, close_guard=False):
    close_guard = close_guard and free_hands and not glove
    limit = READY if close_guard else REACH
    if close_guard: stage.note(close_guard_m=limit)
    strikes, bouts, current = [], [], None
    hands_log = []
    if free_hands:
        stage.note(free_hands=hands_log)
    device, pid = one_eye_share.CardTime(), stage.state().get("pid")
    first = counts(stage.ask("fists", "status"))
    def record(latest):
        stage.note(strikes=strikes, landed={k: v - first[k] for k, v in latest.items()}, approach_mb=watch.peak)
    record(first)
    links = []
    watch.tracking = True
    stage.note(contact_path=watch.points, contact_links=links)
    watch.ends = stage.clock() + FIGHT + 12
    watch(force=True)
    end = stage.clock() + FIGHT
    while stage.clock() < end:
        if not (who := route.somebody()): break
        distance = approach(stage, route, who, limit)
        if distance > limit:
            continue
        hands = None
        regrip = free_hands  # the first guard can also pick up cargo if it squeezes a trigger
        if free_hands:
            hands = dict(attempt=len(strikes) + 1, side=order[len(strikes) % 2])
            if hands_log and hands_log[-1]["attempt"] == hands["attempt"] and "guard" not in hands_log[-1]:
                hands.update(retry_tick=hands_log[-1]["ready"]["tick"], stopping=hand_sample(stage))
            hands_log.append(hands)
        route.person.act(.05, walk=(0, 0))
        if regrip:
            release_for_next(stage, route.person, hands)
            if close_guard:
                ready = prepare_guard(stage, watch, hands, "ready")
                if not ready: continue
                who, distance, _ = ready
            else:
                who = route.somebody()
                if not who: break
                distance = math.dist(row(stage)[20:22], who[:2])
                if distance > REACH:
                    continue
        # Any confirmed stroke may begin a new bout, even if the first indication of a chase is the new guard.
        watch(force=True)
        start, a = len(watch.seen) - 1, device.read()
        stroke = strike(stage, route, who, order[len(strikes) % 2], glove, distance, regrip=regrip,
                        hands=hands, watch=watch, close_guard=close_guard)
        if stroke is None:
            # A closed guard that lost the opponent breaks the bout, even without a swing.
            if "guard" in hands: current = None
            continue
        strikes.append(stroke)
        stroke["seconds"] = round(stage.clock() - watch.began, 3)
        record(stroke["counts_after"])
        if not stroke["close"]:
            current = None
        if not stroke["confirmed"]: continue
        point = stroke["guard_point"]
        if current is not None:
            prev = strikes[current["last"]-1]["guard_point"]
            link = bridge(watch.points[prev:point+1])
            links.append(dict(first=current["last"], last=len(strikes), **link))
            if link["reason"]:
                current = None
            elif link["recovered"]:
                current["recoveries"] += 1
        if current is None:
            current = dict(start=start, a=a, hits=0, closest_m=stroke["guard_m"], first=len(strikes),
                           recoveries=0, first_time=watch.points[point]["time"])
            bouts.append(current)
        current["b"] = device.read()
        watch(force=True)
        current.update(stop=len(watch.seen), hits=current["hits"] + 1, last=len(strikes),
                       guard_span=watch.points[point]["time"]-current["first_time"],
                       closest_m=min(current["closest_m"], stroke["guard_m"]))
    watch.tracking = False
    latest = counts(stage.ask("fists", "status"))
    record(latest)
    watch(force=True)
    def duration(bout):
        return watch.seen[bout["stop"] - 1]["time"] - watch.seen[bout["start"]]["time"]
    stage.note(attempt_seconds=round(watch.seen[-1]["time"] - watch.seen[0]["time"], 3),
               bouts=[dict(first=b["first"], last=b["last"], hits=b["hits"], seconds=round(duration(b), 3),
                           recoveries=b["recoveries"], guard_span=round(b["guard_span"], 3)) for b in bouts])
    if not bouts: stage.unknown("no confirmed fist hits in reach")
    # Keep the longest continuous encounter, from the first confirmed stroke to the last. No empty tail.
    bout = max(bouts, key=duration)
    a, b, hits = bout["a"], bout["b"], bout["hits"]
    seen = watch.seen[bout["start"]:bout["stop"]]
    pairs = seen[-1]["pairs"] - seen[0]["pairs"]
    card = sum(ms for (p, _, engine), ms in one_eye_share.spent(a, b).items() if p == pid and engine == "3D") if a and b else 0
    timing = measurements(stage, form, seen, {"card_ms": round(card / max(1, pairs), 2)})
    timing.update(hits=hits, first=bout["first"], last=bout["last"], recoveries=bout["recoveries"],
                  guard_span=round(bout["guard_span"], 3), closest_m=round(bout["closest_m"], 2), load=load(seen),
                  over_three_pulses=sum(timing["new_every"][4:]), detail=seen[-1].get("own_middle"),
                  screen=[seen[-1].get("eye_width"), seen[-1].get("eye_height")],
                  display_period_ns=seen[-1].get("display_period_ns"), limit=seen[-1].get("pair_limit_hz"))
    stage.note(fight=timing)
    if hits < 2: stage.unknown(f"fewer than two confirmed hits in reach: {hits}")
    if timing["flat_or_fading"] or timing["interval_errors"]: stage.unknown("a break in stereo timing")
    if timing["seconds"] < 4: stage.unknown("less than four seconds of fighting")
    if bout["recoveries"] and (hits < 3 or bout["guard_span"] < 4):
        stage.unknown("recovery needs at least three confirmed gestures spanning four seconds between guards")
    check_picture(stage, form, seen, timing)
    if form == "one_eye":
        stage.expect(not timing["one_eye_both"] and not timing["one_eye_skipped"] and not timing["whys"] and
                     min(timing["one_eye_single"], timing["one_eye_made"]) >= .95 * timing["pairs"], "the fight kept one eye")
    if any(abs(percent - 80) >= 1 for percent in timing["percent"]): stage.unknown("the fight was not drawn at 80 percent")
    stage.expect(not timing["xr_failures"] and timing["own_made"] > timing["pairs"], "the generator stayed up")
    stage.expect(timing["per_s"] >= 29.5, f"30 pairs per second in a fight: {timing['per_s']}")
    stage.note(fight_check=dict(outcome="passed"))
    if glove: glove_check(stage, strikes)


def restore(stage, completed):
    """Try every reset. A failed reset is a separate finding and must never hide why the trial stopped."""
    errors = []
    for name, reset in (("neutral", stage.neutral), ("path", lambda: stage.ask("path", "stop")),
                        ("share", lambda: stage.ask("vr", "share", "auto")),
                        ("form", lambda: stage.ask("set", "picture.form", FIRST)),
                        ("lens", lambda: stage.sim("fov profile"))):
        try:
            reply = reset()
            if isinstance(reply, dict) and reply.get("ok") is False: errors.append(f"{name}: {reply}")
        except Exception as error:
            errors.append(f"{name}: {error}")
    if errors:
        stage.note(cleanup_errors=errors)
        if completed: stage.broken("failed to reset the trial: " + ", ".join(errors))


def run(stage):
    mode = os.environ.get("DS2VR_TRIAL_ROUTE", "camp")
    hand = os.environ.get("DS2VR_TRIAL_FIRST", "r")
    glove = os.environ.get("DS2VR_TRIAL_GLOVE") == "1"
    flash = os.environ.get("DS2VR_TRIAL_FLASH") == "1"
    free_hands = os.environ.get("DS2VR_TRIAL_FREE_HANDS") == "1"
    if mode not in ("nearest", "camp") or hand not in ("l", "r"): stage.unknown("choose nearest or camp and first hand l or r")
    if flash and not (mode == "nearest" and glove): stage.unknown("glove pictures require nearest and GLOVE=1")
    wanted = os.environ.get("DS2VR_TRIAL_FORM", "2")
    form = next((name for name, number in FORMS.items() if str(number) == wanted and number in (2, 3, 4)), None)
    if not form: stage.unknown("choose form 2, 3 or 4")
    if not stage.ask("vr", "status").get("own_frames"): stage.unknown("start with the mod's own frames")
    stage.context["restore_private_scene"] = True
    watch = Watch(stage)
    route = Route(stage, Walker(stage, watch), mode)
    completed = False
    try:
        stage.sim(*LENS)
        if not (stage.ask("vr", "share", "80").get("ok") and stage.ask("set", "picture.form", wanted).get("ok")):
            stage.unknown("the picture could not be chosen")
        route.on_foot()
        for _ in range(10):
            watch()
            stage.pause(.4)
        start = route.position()
        stage.note(departure=start, first_hand=hand)
        if start["action"] != 1 or not start["first_person"]: stage.unknown("not on foot in first person at departure")
        if not route.search(): stage.unknown("no opponent found on this route")
        while True:
            who = route.somebody()
            if not who:
                # The list can turn over while the camp loads. Stop moving and use only a fresh target.
                route.person.act(.1, walk=(0, 0))
                for _ in range(14):
                    stage.pause(.1)
                    watch()
                    if who := route.somebody(): break
                if not who: stage.unknown("lost the opponent before timing")
            if approach(stage, route, who) <= NEAR: break
        route.person.act(.15, walk=(0, 0))
        stage.note(engagement=route.position())
        if flash: photograph(stage, route, hand)
        fight(stage, route, watch, form, glove, "lr" if hand == "l" else "rl", free_hands=free_hands,
              close_guard=os.environ.get("DS2VR_TRIAL_CLOSE_GUARD") == "1")
        completed = True
    finally:
        stage.note(route=route.way, walk_seconds_xyz=watch.way, approach_samples=watch.trail,
                   targets_seconds_count_xyz=watch.targets, peak_mb=watch.peak)
        restore(stage, completed)
