"""A game whose card and processor have clocks, with the ideas of 24 December 2026 that may cost something."""
from unittest import mock

import ideas_cost
from fake_one_eye import FormsPlayer


class IdeasPlayer(FormsPlayer):
    """20 ms of the card and 12 of the camera's thread a pair, and with the ideas on `card` and `processor` more. `drifts`: each visit costs
    that much more of that thread than the one before. `lacks`: a name that this build does not have. `blind`: no clock of the processor."""

    def __init__(self, card=0., processor=0., drifts=0., lacks="", blind=False):
        super().__init__()
        self.card, self.processor, self.drifts, self.lacks, self.blind = card, processor, drifts, lacks, blind
        self.numbers, self.visits, self.ran, self.weighed = {}, 0, 0, 0
        self.looked, self.folder = 0, self.stage.folder
        self.patch = mock.patch.object(ideas_cost, "CardTime", lambda: mock.Mock(read=self.weigh))

    def on(self):
        return self.numbers.get("idea.map", "1") == "1"

    def weigh(self):
        pairs = round(self.time * self.PAIRS)
        self.ran, self.weighed = self.ran + (pairs - self.weighed) * (20 + self.card * self.on()), pairs
        return {(self.stage.state().get("pid"), 0, "3D"): self.ran * 1e4}, 0, 0

    def answer(self, *words, patience=20):
        if words[0] == "set" and words[1].startswith("idea."):
            self.visits += words[1] == "idea.map"
            self.numbers[words[1]] = words[2]
            return {"ok": words[1] != self.lacks}
        if words == ("threads",):
            share = lambda ms: ms * self.PAIRS / 10
            camera = 12 + self.processor * self.on() + self.drifts * self.visits
            busiest = [[1, "camera Main", share(camera)], [2, "Worker", share(9)]]
            return {"ok": True, "threads": {} if self.blind else {"ms": 5000, "cores": share(camera + 12) / 100, "busiest": busiest}}
        return super().answer(*words, patience=patience)
