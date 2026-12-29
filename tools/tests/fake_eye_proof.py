"""Stand-in for the three private samples and the measured extent."""
import json
import math

from fake_perf import PerfPlayer


def proof(folder, pid=7, run=1, moving=False):
    folder.mkdir()
    frames = []
    for i in range(3):
        theta = math.radians(i/3 if moving else 0)
        q = [0, math.sin(theta/2), 0, math.cos(theta/2)]
        eyes = [dict(fov=[-.8, .7, -.8, .8], orientation=q,
                     position=[x*math.cos(theta), 1.7, -x*math.sin(theta)])
                for x in (-.0315, .0315)]
        row = dict(id=120+i+10*run, publication=20+i+10*run, serial=50+i+10*run, lease=77, epoch=1,
                   source_display=1_000_000_000*run+i*22_222_222, display=1_000_000_000*run+11_111_111+i*22_222_222,
                   present=4000*run+i*22,
                   extent=[80, 96], crop=[0, 40, 80, 26], source_format=24, target_format=29, decode=2, detail=65,
                   eyes=eyes, estimated_draw=70+i)
        row["file"] = f"{row['id']}.raw"
        with (folder / row["file"]).open("wb") as file:
            file.truncate(80*26*16)
        frames.append(row)
    doc = dict(schema=1, pid=pid, run=run, stage="same_list_eye_copy", frames=frames)
    (folder / "capture.json").write_text(json.dumps(doc), encoding="utf-8")
    return doc


class EyeProofPlayer(PerfPlayer):
    def simulate(self, *lines):
        if lines == ("head orbit 15 2800",):
            self.orbit = self.time
        else:
            super().simulate(*lines)

    def answer(self, *words, patience=20):
        if words[:2] == ("vr", "eye-proof"):
            if words[-1] == "arm":
                self.trace_run += 1
            elif words[-1] == "save":
                folder = self.stage.folder / f"private-{self.trace_run}"
                proof(folder, self.stage.pid, self.trace_run, self.orbit is not None)
                return dict(ok=True, run=self.trace_run, folder=str(folder))
            return dict(ok=True, run=self.trace_run, ready=True)
        status = super().answer(*words, patience=patience)
        if words == ("vr", "status"):
            status.update(eye_width=80, eye_height=96)
            latest = status["pair_path"]["latest"]
            latest.update(dlss_input_left=48, dlss_input_right=48, dlss_input_height=64,
                          dlss_output_left=80, dlss_output_right=80, dlss_output_height=96,
                          publication=27+10*self.trace_run, pose_serial=57+10*self.trace_run)
            latest["eye_copy"].update(transfer="pq_2020", view_format=24, width=80, height=96,
                                      source_width=80, source_height=96)
        return status
