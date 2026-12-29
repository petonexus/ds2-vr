"""Give the extent trials a runtime with a witnessed non-default atlas."""
from math import log2

from fake_clarity import ClarityPlayer
from fake_perf import PerfPlayer


class ExtentPlayer(PerfPlayer):
    def __init__(self):
        super().__init__()
        self.rect = [0, 0, 1792, 2016]
        self.mip = max(log2(.598) - .3, -1.5)
        self.extra = -.7

    def capture(self, name, *, full):
        self.stage.pause(.1)
        return super().capture(name, full=full)

    def answer(self, *words, patience=20):
        if words == ("path", "marks", "latest"):
            return ClarityPlayer.answer(self, *words, patience=patience)
        if words == ("view", "pair"):
            whole = [0, 0, 2144, 1208]
            return dict(pulse=dict(dlss=True, renderer=dict(aa=8, dynamic=False, scale=.598), viewport=whole,
                                   output=dict(count=2, requested=.598, sizes=[3584, 2016] * 2, first=whole,
                                               second=[0, 0, 1072, 1208], mip_bias=self.mip)))
        reply = super().answer(*words, patience=patience)
        if words == ("vr", "status"):
            reply.update(eye_width=1792, eye_height=2016)
            item = reply["pair_path"]["latest"]
            item.update(dlss_input_left=1072, dlss_input_right=1072, dlss_input_height=1208,
                        dlss_output_left=1792, dlss_output_right=1792, dlss_output_height=2016)
            item["eye_copy"].update(source_width=1792, source_height=2016, width=1792, height=2016)
        if words == ("post",):
            reply.update(mip_bias=self.mip, mip_extra=self.extra)
        return reply
