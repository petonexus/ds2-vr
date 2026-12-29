"""The trial of the clouds' first pass: what its pictures are worth where the switch was refused or its way never gone."""
import sys
import unittest
from pathlib import Path

sys.path[:0] = [str(Path(__file__).resolve().parents[1]), str(Path(__file__).resolve().parent)]
import stage as stages
import trial
from fake_player import Player


class CloudPlayer(Player):
    """`refused`: the visit whose switch the mod does not take."""

    def __init__(self, line="", refused=None):
        super().__init__()
        self.refused, self.asked = refused, []
        log = self.stage.sim_folder / "profile/AppData/Local/ds2vr/ds2vr.log"
        log.parent.mkdir(parents=True)
        log.write_text(f"version 1 is running\n{line}\n", encoding="utf-8")
        self.stage.folder = self.stage.sim_folder / "trials/001-several/cloudlens"  # as one of several trials in one turn has it
        self.stage.folder.mkdir(parents=True)

    def answer(self, *words, patience=20):
        if words[:2] == ("set", "clouds.lens"):
            self.asked.append(words[2])
            return {"ok": len(self.asked) - 1 != self.refused}
        return super().answer(*words, patience=patience)


class CloudLens(unittest.TestCase):
    LINE = "the clouds' first pass sees from -3.31 to 1.38 and from -1.43 to 1.43"

    def test_there_and_back_with_the_line_of_the_log(self):
        player = CloudPlayer(self.LINE)
        trial.load("cloudlens")(player.stage)
        self.assertEqual(player.asked, ["0", "1", "1", "0", "0"])

    def test_a_way_that_was_never_gone_fails_also_among_several(self):
        with self.assertRaisesRegex(stages.Failed, "the log says: the clouds' first pass"):
            trial.load("cloudlens")(CloudPlayer().stage)

    def test_a_switch_that_was_refused_leaves_the_pictures_unknown(self):
        for visit, way in ((1, "1"), (3, "0")):
            with self.subTest(visit), self.assertRaisesRegex(stages.Unknown, f"does not take clouds.lens {way}"):
                trial.load("cloudlens")(CloudPlayer(self.LINE, refused=visit).stage)


if __name__ == "__main__":
    unittest.main()
