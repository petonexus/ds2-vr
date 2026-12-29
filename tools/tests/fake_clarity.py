"""A calibrated pair stream with independently controllable native dimensions and final headset transfer."""
import json

from fake_player import Player


class ClarityPlayer(Player):
    def __init__(self):
        super().__init__()
        self.mutate = lambda scale, latest: None
        self.stage.context["views"] = [{"width": 2064, "height": 2208}] * 2
        self.stage.look.side_effect = self.capture
        self.rect = [0, 0, 1536, 1728]
        self.layers = [dict(type="projection", layerFlags=0)]

    def capture(self, name, *, full):
        self.stage.look.return_value.numbers = {"size": [2064, 2208]}
        views = [dict(eye=i, imageArrayIndex=i, imageRect=self.rect, layer=len(self.layers) - 1, fovRadians=[-.94, .77, .96, -.96])
                 for i in range(2)]
        data = dict(width=2064, height=2208, layerCount=len(self.layers), layers=self.layers,
                    capturePoint="post_compositor", submittedProjectionViews=views)
        (self.stage.folder / f"{name}.json").write_text(json.dumps(data), encoding="utf-8")
        return self.stage.look.return_value

    def answer(self, *words, patience=20):
        reply = super().answer(*words, patience=patience)
        if words == ("path", "marks", "latest"):
            reply["marks"][-1][1] = self.pairs
            return reply
        if words != ("vr", "status"):
            return reply
        scale = self.panel.fit["render_scale_percent"]
        width, height = {60: (920, 1040), 65: (992, 1120), 70: (1072, 1208)}.get(scale, (0, 0))
        copy = dict(transfer="srgb_shader", view_format=28, source_width=1536, source_height=1728, width=1536, height=1728,
                    pixel_matched=True, detail_percent=self.panel.fit["sharpness_percent"])
        latest = dict(native="two_eyes", pose="same_epoch", delivery="fresh", outcome="stereo", publication=self.pairs,
                      pose_serial=self.pairs, sent_lease=77, drawn_lease=77, source_epoch=1, submission_epoch=1,
                      dlss_input_left=width, dlss_input_right=width, dlss_input_height=height,
                      dlss_output_left=1536, dlss_output_right=1536, dlss_output_height=1728, eye_copy=copy)
        self.mutate(scale, latest)
        reply.update(eye_width=1536, eye_height=1728, frame_generation=False, ofxr_clock=False, display_period_ns=11111111,
                     sample_tick_ms=round(self.time * 1000) + 1, panel=False, wrist_seen=False,
                     pair_limit_hz=45, pair_path=dict(xr_session_generation=2, fresh=self.pairs, latest=latest),
                     render_scale_percent=scale, sharpness_percent=self.panel.fit["sharpness_percent"])
        return reply
