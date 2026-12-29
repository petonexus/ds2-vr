"""Deterministic clock, camera and 45/90 delivery for the no-capture trials."""
import math
from unittest import mock

from fake_clarity import ClarityPlayer
from fake_player import Player
import perf_measure


class SmoothTurnPlayer(Player):
    def __init__(self, turning=True):
        super().__init__()
        self.panel.fit["smooth_turn_dps"] = 0
        self.path_started = self.turn_started = 0
        self.turning = turning
        self.shown = {"pictures": 7, "stood": 0, "uneven": 0, "drawn_stood": 0, "drawn_uneven": 1, "turned_millidegrees": 90,
                      "refreshes": [7, 0, 0, 0, 0, 0], "delay_ms": 95.}
        self.uneven = 0  # pictures of a turn that the mod shows by steps of another size

    def stick(self, x, y, side="l"):
        if side == "r" and x > 0:
            self.turn_started = self.time
        elif side == "r" and self.turn_started and self.turning:
            now = self.shown
            self.shown = now | {"pictures": now["pictures"] + 180, "drawn_uneven": now["drawn_uneven"] + 30, "uneven": now["uneven"] + self.uneven}
            self.turn_started = 0
        super().stick(x, y, side)

    def answer(self, *words, patience=20):
        if words == ("vr", "status"):
            return super().answer(*words, patience=patience) | {"turn_steps": self.shown}
        if words == ("path", "start"):
            self.path_started = self.time
            return {"ok": True}
        if words == ("path",) or words[:2] == ("path", "marks"):
            count = int((self.time - self.path_started) * 45)
            rows = []
            for index in range(int(words[2]) + 1 if len(words) == 3 else count + 1, count + 1):
                at = self.path_started + index / 45
                yaw = -math.radians(self.panel.fit["smooth_turn_dps"] * max(0, at - self.turn_started)) if self.turning else 0
                rows.append([index, at * 1000, *([0] * 12), -math.sin(yaw), math.cos(yaw)])
            return {"ok": True, "count": count, "frames": rows, "marks": [[0, row[0]] for row in rows]}
        return super().answer(*words, patience=patience)


class PerfPlayer(ClarityPlayer):
    def __init__(self):
        super().__init__()
        self.stage.context["scene"] = "slope-2"
        self.stage.pid, self.stage.version = 7, 9
        self.orbit = None
        self.path_start, self.path_stop = 0, None
        self.trace_run = 0

    def clock(self):
        return self.time

    def qpc(self):
        return 100000 + 1000 * self.time

    def bend(self, *words, **args):
        self.orbit = None
        return super().bend(*words, **args)

    def simulate(self, *lines):
        if lines == ("head orbit 60 12000",):
            self.orbit = self.time
        else:
            super().simulate(*lines)

    def simulator(self):
        yaw = 60 * min(12, self.time - self.orbit) if self.orbit is not None else 0
        return {"head": {"ypr": [yaw % 360, 0, 0]}}

    def run_trial(self, run):
        with mock.patch.object(perf_measure, "qpc_ms", self.qpc), mock.patch.object(
            perf_measure.time, "get_clock_info", return_value=mock.Mock(implementation="QueryPerformanceCounter()")
        ):
            run(self.stage)

    def answer(self, *words, patience=20):
        if words[:2] == ("vr", "trace"):
            if words[2] == "start":
                self.trace_run += 1
            info = dict(ok=True, run=self.trace_run, qpc_hz=1000000)
            if words[2] == "stop":
                info.update(publications=1, frames=1, invalidated=False, lost=False, overflow=False)
            if words[2] in ("publications", "frames"):
                return info | dict(after=0, next=1, rows=[{}])
            return info
        if words == ("status",):
            return dict(running=True, faults=0, version=self.stage.version)
        if words == ("time",):
            return dict(ok=True, hooks={"Show": dict(calls=int(self.time * 45), us=self.time * 4500)})
        if words == ("view", "pair"):
            percent = self.panel.fit["render_scale_percent"]
            width, height = perf_measure.INPUTS[percent]
            part = (max((2 * width - 8) / 3072, (height - 8) / 1728) + min(2 * width / 3072, height / 1728)) / 2
            whole = [0, 0, 2 * width, height]
            return dict(pulse=dict(dlss=True, renderer=dict(aa=8, dynamic=False, scale=part), viewport=whole,
                                   output=dict(count=2, requested=part, sizes=[3072, 1728] * 2, first=whole,
                                               second=[0, 0, width, height])))
        if words == ("path", "start"):
            self.path_start, self.path_stop = self.qpc(), None
            return {"ok": True}
        if words == ("path", "stop"):
            self.path_stop = self.qpc()
            return {"ok": True}
        if words and words[0] == "path":
            end = self.qpc() if self.path_stop is None else self.path_stop
            count = round((end - self.path_start) * .045)
            after = int(words[1]) if len(words) > 1 else 0
            return dict(count=count, frames=[
                [i, self.path_start + i / .045, 0, 1.7, 0, 0, 1, 0, 0, 0, 1]
                for i in range(after + 1, min(count, after + 150) + 1)])
        if words == ("vr", "status"):
            self.pairs = round(self.time * 45) + 1
        reply = super().answer(*words, patience=patience)
        if words != ("vr", "status"):
            return reply
        n = self.pairs
        counts = dict.fromkeys(perf_measure.COUNTERS, 0)
        counts.update(pairs=n, stereo_unique=n, stereo_reused=n, measured_pairs=n, present_to_copy_us=12*n,
                      frames=2*n, frames_repeated=n, heads_named=n)
        reply.update(counts, ok=True, pair_path_qpc_hz=1000000)
        path = reply["pair_path"]
        path.update(reused=n, failed=0, empty=0, incompatible=0, ring_publications_not_taken=0,
                    takes_without_stereo_submission_before_replacement=0, fresh_with_two_eye_calls=n,
                    fresh_with_same_epoch_pose=n, fresh_with_two_eye_calls_and_pose=n)
        finish = round(self.qpc() * 1000)
        path["latest"].update(id=n, submission_ring_id=n, submission_publication=n,
                              end_frame_return_qpc=finish, present_qpc=finish - 12000)
        return reply
