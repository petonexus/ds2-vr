"""Can the player get out of a real hold with B while Punch on B is off?

Use the private vehicle scene. Observe the fighting plugin and the pad separately. Missing observations
are not evidence of a release. DS2VR_TRIAL_CONTROL=1 watches the same hold without pressing anything.
DS2VR_TRIAL_POSITIVE=1 turns Punch on B on only in the simulator's private profile for this trial.
DS2VR_TRIAL_BALANCE=1 holds both triggers from the lookout and walks briefly through contact.
DS2VR_TRIAL_RETREAT=1 also steps back after release to demonstrate recovered control.
"""
from datetime import datetime
import math
import os

import figures_way
import gpu_meter
import stage as stages
from human_ride import apart, heading

WAIT, WALK, PRESSES, BUTTON_MS = 26, 15, 8, 155
# Estimated from the left lens in S112 #003 and 055547 #003. Start at the lookout,
# then walk into view as in the two headset recordings. A picture of a figure is never proof of a hold.
TARGET = (2389., 650.)
BUTTON = 0x2000
ESCAPES = (4, 0x13)  # decima::EscapeMove, never an ordinary strike
EASE, LIMIT = 2.4, 4.0  # metres beyond first contact to let the stick go, then the hard limit


def try_guard(held):
    """Read TRY_GUARD_IS_LEFT/RIGHT (137/138) from the fifth ActionFlags word."""
    flags = held.get("flags")
    words = flags.split() if isinstance(flags, str) else []
    if len(words) <= 4 or len(words[4]) != 8:
        return None
    try:
        guard = int(words[4], 16)
    except ValueError:
        return None
    return dict(left=bool(guard & (1 << 9)), right=bool(guard & (1 << 10)))


def context(stage):
    """Separate game replies around a sample, for diagnosis only."""
    def optional(*words):
        try:
            return stage.ask(*words, patience=.10)
        except stages.Broken:
            return {}

    balance = optional("balance")
    vitals = optional("vitals")
    breath = (vitals.get("breath") or {}).get("current") if vitals.get("ok") else None
    return dict(balance={name: balance.get(name) for name in
                         ("active", "unstable", "left_strap", "right_strap", "left_held", "right_held")}
                if balance.get("ok") else None,
                breath_current=breath)


class Approach:
    """Use the existing truck and walk, checking for a hold on the way in as well as at the figures."""
    class Caught(Exception):
        pass

    def __init__(self, stage, balance):
        self.stage, self.check_at, self.peak = stage, 0, 0
        self.track, self.yaw = [], 0
        self.balance, self.braced, self.advancing = balance, False, False
        self.touch, self.origin = None, None
        self.next_context = 0.

    def __getattr__(self, name):
        return getattr(self.stage, name)

    def pause(self, seconds):
        self.stage.pause(seconds)
        if self.touch is not None: return
        if self.clock() >= self.check_at:
            self.peak = max(self.peak, gpu_meter.held(self.stage))
            self.check_at = self.clock() + .5
        arms = self.ask("arms")
        if arms.get("clung") is True:
            self.touch = self.clock()
            held = arms.get("held") or {}
            self.note(first_touch=dict(local=datetime.now().astimezone().isoformat(timespec="milliseconds"),
                                       held_at=arms.get("held_at"), action=held.get("action"), try_guard=try_guard(held),
                                       tick=self.ask("vr", "status").get("sample_tick_ms")))
            raise self.Caught

    def eyes(self):
        vr = self.ask("vr", "status")
        if vr.get("state") != "eyes" or not vr.get("first_person"):
            self.unknown("lost the first-person view near the figures")

    def ground(self):
        """Keep the ground for inspection. Do not wait for a picture during a button press."""
        self.eyes()
        self.head(self.yaw, -45)
        self.stage.pause(.15)
        self.picture("ground")

    def approach(self):
        now = figures_way.row(self.stage)
        if not math.dist(now[20:22], figures_way.THERE) <= 5 or not 105 <= now[22] <= 112:
            self.unknown(f"outside the lookout on foot: {now[20:23]}")
        self.eyes()
        self.yaw = apart(heading(*now[14:16]), figures_way.toward(now, TARGET))
        self.head(self.yaw)
        self.pause(1.6)
        self.picture("figure")
        self.pause(.05)
        self.eyes()
        if self.balance:
            self.sim("trigger l 1", "trigger r 1")
            self.braced = True
            self.pause(.08)
        self.note(before_hold=context(self.stage))
        began, next_check, closest = self.clock(), 0, math.inf
        self.stick(0, 1)
        while (elapsed := self.clock() - began) < WALK:
            self.pause(.06)
            if elapsed < next_check: continue
            next_check = elapsed + .35
            self.eyes()
            now = figures_way.row(self.stage)
            gap = math.dist(now[20:22], TARGET)
            self.track.append([round(elapsed, 2), *[round(v, 1) for v in now[20:23]], round(gap, 1)])
            if not math.dist(now[20:22], figures_way.THERE) <= 37 or not 103 <= now[22] <= 113:
                self.unknown("left the approach to the figure")
            if gap < 2 or gap > closest + 2: break
            closest = min(closest, gap)
        self.stick(0, 0)
        while (elapsed := self.clock() - began) < WAIT:
            self.pause(.05)
            if elapsed >= next_check:
                self.eyes()
                next_check = elapsed + .5
        self.ground()
        self.unknown("no hold observed on the way in or near the figure")

    def arrive(self):
        try:
            figures_way.find(self)
            self.approach()
        except self.Caught:
            self.advancing = self.balance and self.braced
            self.origin = figures_way.row(self.stage)[20:23]
            self.note(held_xyz=[round(v, 1) for v in self.origin])
            self.stick(0, .72 if self.advancing else 0)
            if self.balance and not self.braced: self.unknown("caught before the triggers could be held")

    def limit(self, sample):
        if not self.balance: return
        pos = figures_way.row(self.stage)[20:23]
        travel = math.dist(pos, self.origin)
        sample["metres"] = round(travel, 2)
        if not travel <= LIMIT or not math.dist(pos[:2], figures_way.THERE) <= 37 or not 103 <= pos[2] <= 113:
            self.stick(0, 0)
            self.unknown("dragged beyond the contact limit")
        if self.advancing and (travel >= EASE or self.clock() - self.touch >= 1.0 or not sample["clung"]):
            self.stick(0, 0)
            self.advancing = False

    def after_hold(self):
        """Observe a possible return from action 12. No button or stick input, and no credit for a late release."""
        late = []
        for seconds in (1., 2., 3., 4.25):
            left = self.touch + seconds - self.clock()
            if left <= 0 and seconds < 4: continue
            if left > 0: self.stage.pause(left)
            vr = self.ask("vr", "status")
            arms, pad = self.ask("arms"), self.ask("pad", "status")
            buttons = pad.get("buttons")
            held = arms.get("held") or {}
            late.append(dict(seconds=round(self.clock() - self.touch, 3), tick=vr.get("sample_tick_ms"),
                             state=vr.get("state"), action=held.get("action"), try_guard=try_guard(held),
                             held_at=arms.get("held_at"), clung=arms.get("clung"), melee=arms.get("melee"),
                             b=None if buttons is None else bool(buttons & BUTTON), lt=pad.get("lt"), rt=pad.get("rt"),
                             ly=pad.get("ly"), context=context(self.stage)))
            self.note(after_hold=late)


def read(stage, rows, *, require_triggers=True):
    arms = stage.ask("arms")
    pad = stage.ask("pad", "status")
    down = pad.get("buttons")
    vr = stage.ask("vr", "status")
    move = arms.get("melee") or {}
    held = arms.get("held") or {}
    row = dict(tick=vr.get("sample_tick_ms"), held_at=arms.get("held_at"), clung=arms.get("clung"),
               b=None if down is None else bool(down & BUTTON), escape=vr.get("blow_escape"),
               count=move.get("count"), native=move.get("native"), move_tick=move.get("tick"),
               pairs=vr.get("pairs"), action=held.get("action"), gate=move.get("gate"),
               lt=pad.get("lt"), rt=pad.get("rt"), ly=pad.get("ly"))
    rows.append(row)
    missing = None in row.values()
    row["try_guard"] = try_guard(held)
    if (vr.get("state") != "eyes" or not vr.get("first_person") or missing or
            not isinstance(row["clung"], bool) or not 0 <= row["tick"] - row["held_at"] <= 250):
        stage.unknown("lost a current hold, pad, fighting or stereo sample")
    if require_triggers and row["clung"] and os.environ.get("DS2VR_TRIAL_BALANCE") == "1" and min(row["lt"], row["rt"]) < 200:
        stage.unknown("both triggers were not held on the pad during the grip")
    stage.limit(row)
    # Do not put the extra pipe reads on the path that observes a B press or its release.
    if require_triggers and row["action"] == 12 and not row["b"] and stage.clock() >= stage.next_context:
        stage.next_context = stage.clock() + .25
        row["context"] = context(stage.stage)
    return row


def observe(stage, rows, first):
    """Without B do not credit any natural release to the mod."""
    until = stage.clock() + 1.5
    while stage.clock() < until:
        stage.pause(.05)
        now = read(stage, rows)
        if now["b"]: stage.unknown("B was not up throughout the control")
        if not now["clung"]: break
    stage.note(no_button=dict(held_ms=now["tick"] - first["tick"], still_held=now["clung"],
                              moves=now["count"] - first["count"], tries=now["escape"] - first["escape"]))
    if now["tick"] - first["tick"] < 250: stage.unknown("the control hold was too short")


def after_choice(stage, chosen, now, released_at):
    if (now["count"] != chosen["count"] or now["move_tick"] != chosen["move_tick"] or
            now["gate"].get("chosen") != chosen["gate"].get("chosen")):
        stage.unknown("another move was chosen after the escape")
    if released_at is not None:
        stage.expect(not now["clung"], "caught again after the chosen escape")
    elif not now["clung"]:
        return now["tick"]
    return released_at


def finish_escape(stage, rows, chosen, now, released_at, deadline):
    """Wait for a release before moving. Require sustained walking after the animation."""
    stage.neutral()
    stage.advancing = False
    walking = now["action"] == 1 and not now["clung"]
    retreat = stage.balance and os.environ.get("DS2VR_TRIAL_RETREAT") == "1"
    free_samples, stepping, origin = 0, False, None
    while stage.clock() + .1 <= deadline:
        if retreat and released_at is not None and not stepping:
            stage.stick(0, -.85)
            stepping = True
        if retreat and walking and origin is None:
            origin = figures_way.row(stage.stage)[20:22]
        stage.pause(.1)
        fresh = read(stage, rows, require_triggers=False)
        if stage.clock() > deadline:
            break
        if fresh["b"] or any(fresh[key] <= now[key] for key in ("tick", "held_at", "pairs")):
            stage.unknown("lost a fresh sample with B up after the chosen escape")
        released_at = after_choice(stage, chosen, fresh, released_at)
        free = fresh["action"] == 1 and not fresh["clung"]
        if walking:
            if not free:
                stage.unknown("could not sustain free walking after the chosen escape")
            if retreat and fresh["ly"] > -10000:
                stage.unknown("the pad did not confirm the step away")
            free_samples += 1
            if free_samples == 5:
                if retreat:
                    stage.stick(0, 0)
                    distance = math.dist(origin, figures_way.row(stage.stage)[20:22])
                    stage.note(retreat_metres=round(distance, 3))
                    if not distance > .12:
                        stage.unknown("the player did not move after release")
                return released_at
        walking = free
        now = fresh
    stage.unknown("the chosen escape ended the observation window without returning to sustained free walking")


def escape(stage, rows, first):
    previous = first
    read_basic_context = False
    for press in range(PRESSES):
        # No fighting tries reached the game in action 12 (030512 #001). Wait only within the original series.
        while previous["action"] == 12 and previous["clung"]:
            if stage.clock() - stage.touch > 2.2: return False
            stage.pause(.06)
            previous = read(stage, rows)
        if previous["action"] != 1 or stage.clock() - stage.touch > 2.2: return False
        if not previous["clung"] or previous["b"]: stage.unknown("no hold with B up before the next press")
        if not read_basic_context:
            previous["context"] = context(stage.stage)
            read_basic_context = True
            previous = read(stage, rows)
            if previous["action"] != 1 or not previous["clung"] or previous["b"] or stage.clock() - stage.touch > 2.2:
                return False
        stage.press("b", BUTTON_MS)
        stage.pause(.04)
        during = read(stage, rows)
        if not during["b"]: stage.unknown("the pad did not see B down")
        if not during["clung"]: stage.unknown("the hold ended before B was observed down")
        end, chosen, deadline, released_at = stage.clock() + .3, None, None, None
        now = during
        while True:
            if chosen is not None:
                released_at = after_choice(stage, chosen, now, released_at)
            elif now["count"] > previous["count"]:
                stage.expect(now["native"] in ESCAPES, f"the chosen move was an escape: {now}")
                if (now["count"] == previous["count"] + 1 and now["clung"] and now["b"] and
                        previous["tick"] <= now["move_tick"] <= now["tick"] and now["escape"] > previous["escape"]):
                    chosen, deadline = now, stage.clock() + 3.
                    stage.note(accepted_escape=dict(native=now["native"], tick=now["move_tick"], action=now["action"]))
            if not now["b"]: break
            if stage.clock() > end: stage.unknown("B did not come back up")
            stage.pause(.03)
            now = read(stage, rows)
        if chosen is not None:
            released_at = finish_escape(stage, rows, chosen, now, released_at, deadline)
            stage.note(released=True, presses=press + 1, held_ms=released_at - first["tick"])
            return True
        stage.pause(.055)
        previous = read(stage, rows)
        if not previous["clung"]: stage.unknown("no fresh accepted escape move during a held B")
    return False


def positive_setting(stage, value):
    stage.ask("panel", "set", "punch_on_b", str(value))
    if (stage.ask("panel").get("fit") or {}).get("punch_on_b") != value:
        stage.broken(f"could not verify Punch on B = {value} in the temporary simulator profile")


def run(stage):
    if stage.context.get("scene") != "vehicle" or not callable(stage.reload):
        stage.broken("escapehold requires a reloadable private copy of vehicle")
    control = os.environ.get("DS2VR_TRIAL_CONTROL") == "1"
    positive = os.environ.get("DS2VR_TRIAL_POSITIVE") == "1"
    balance = os.environ.get("DS2VR_TRIAL_BALANCE") == "1"
    if positive:
        first = stage.first or {}
        if (control or first.get("runtime") != "xr-sim" or first.get("sim_pid") != stage.pid or
                stage.folder.parent != stage.sim_folder / "trials"):
            stage.broken("positive control requires a matching simulator trial and a B press")
    if (stage.ask("panel").get("fit") or {}).get("punch_on_b") != 0:
        stage.unknown("the test must start with Punch on B off")
    stage.context["restore_private_scene"] = True
    approach, rows = Approach(stage, balance), []
    try:
        if positive: positive_setting(stage, 1)
        approach.arrive()
        first = read(approach, rows)
        if not first["clung"] or first["b"]: stage.unknown("no confirmed grip with B up")
        if control: observe(approach, rows, first)
        elif not escape(approach, rows, first):
            stage.unknown("the walking escape window closed without a confirmed release")
        approach.ground()
    except (stages.Unknown, stages.Failed):
        if approach.touch is not None:
            stage.neutral()
            approach.after_hold()
        raise
    finally:
        stage.note(control=control, positive=positive, balance=balance, escape_samples=rows, peak_mb=approach.peak,
                   approach=approach.track, approach_yaw=round(approach.yaw, 1))
        try:
            stage.neutral()
        finally:
            try:
                stage.ask("path", "stop")
            finally:
                if positive:
                    positive_setting(stage, 0)
                    stage.note(punch_restored=True)
