import json
import sys
import tempfile
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))

import machine
import new_game


def reviewed(seen, sample, clock, serial, pages, tick):
    seen.picture(f"choice-{serial:02d}")
    return True


class Opening:
    def __init__(self, *, extra_page=False, displaced=False, returned=True, failed=True, early_flat=False):
        self.seconds = 0.0
        self.chosen = self.pushed = None
        self.inputs, self.checks = [], []
        self.extra_page, self.displaced, self.returned = extra_page, displaced, returned
        self.failed, self.early_flat = failed, early_flat

    def clock(self):
        return self.seconds

    def beat(self, seconds):
        self.seconds += seconds

    def sim(self, input_line):
        self.inputs.append(input_line)
        if input_line == "btn a press 150":
            self.chosen = self.seconds
        elif input_line == "stick l 0 0.55":
            self.pushed = self.seconds

    def picture(self, name):
        self.inputs.append(name)

    def expect(self, name, good, detail=""):
        self.checks.append((name, good, detail))

    def sample(self):
        row = dict(tick=round(1000 * self.seconds), state="screen", faults=0)
        if self.chosen is None:
            return dict(row, pages=[38] if self.seconds < .3 else [37])
        age = self.seconds - self.chosen
        if self.extra_page:
            return dict(row, pages=[71])
        if age < .8:
            return dict(row, pages=[12], scene_failed=0, scene_flat=int(self.early_flat))
        if age < 1.8:
            return dict(row, pages=[], scene_failed=int(self.failed), scene_flat=int(self.failed and self.returned))
        forward = 0 if self.pushed is None else int(1000 * (self.seconds - self.pushed))
        epoch = 2 if self.displaced and self.pushed is not None else 1
        return dict(row, pages=[], walk_ready=True, forward_mm=max(0, forward), epoch=epoch,
                    origin_x_mm=1080, origin_y_mm=-2070,
                    scene_failed=int(self.failed), scene_flat=int(self.failed and self.returned))


class NewGame(unittest.TestCase):
    def test_continuation_uses_only_the_checkpoint_and_profile_created_in_the_first_copy(self):
        with tempfile.TemporaryDirectory() as temporary:
            root = Path(temporary).resolve()
            actual = root / "saves"
            run, prior = root / "20261228-020000", root / "20261228-010000"
            account = Path("profile/Documents/saves/account")
            home = Path("profile/AppData/Local/ds2vr")
            for folder in (actual / "account", run / account, prior / account):
                folder.mkdir(parents=True)
                (folder / "manualsave7.dat").write_bytes(b"old save")
                (folder / "profile.dat").write_bytes(b"original")
                (folder / "game_settings.cfg").write_bytes(b"offline")
            record = {"game": {"save_dir": str(actual)}}
            new_game.prepare_copy(prior, {"USERPROFILE": prior / "profile"}, record)
            (prior / home).mkdir(parents=True)
            (prior / home / "fit.json").write_text('{"version":4, "first_steps":1}')
            (prior / "new-game.json").write_text('{"walk_mm":186,"origin_x_mm":20,"origin_y_mm":-10}')
            (prior / "exit.json").write_text('{"code":0,"origin":"player visit"}')
            (prior / "player.json").write_text('[{"ok":true}]')
            audit = {"backup": "fixture", "installation": "same", "saves": "same", "graphics": "same"}
            (prior / "audit.json").write_text(json.dumps(audit))
            archive = prior / "before-new-game/account/manualsave7.dat"
            slot = prior / account / "checkpointsave0.dat"
            slot.write_bytes(archive.read_bytes())
            (prior / account / "profile.dat").write_bytes(b"saved after first walk")
            resume = new_game.Continue(prior.name)
            profile = {"USERPROFILE": run / "profile", "LOCALAPPDATA": run / "profile/AppData/Local"}
            with self.assertRaises(machine.Failed):
                resume.prepare(run, profile, record)
            slot.write_bytes(b"new save")
            (prior / "audit.json").write_text(json.dumps(dict(audit, saves="different")))
            with self.assertRaises(machine.Failed):
                resume.prepare(run, profile, record)
            (prior / "audit.json").write_text(json.dumps(audit))
            self.assertEqual(resume.prepare(run, profile, record), 1)
            self.assertEqual((run / account / slot.name).read_bytes(), b"new save")
            self.assertEqual((run / account / "profile.dat").read_bytes(), b"saved after first walk")
            self.assertEqual((run / account / "game_settings.cfg").read_bytes(), b"offline")
            self.assertFalse((run / account / "manualsave7.dat").exists())
            self.assertEqual((actual / "account/manualsave7.dat").read_bytes(), b"old save")
            self.assertEqual((actual / "account/profile.dat").read_bytes(), b"original")
            saved = json.loads((run / "continue-input.json").read_text())
            self.assertEqual(saved["slot_count"], 1)
            self.assertEqual(saved["checkpoint"]["sha256"], new_game.saves.digest(slot))
            self.assertNotIn("account", json.dumps(saved))
            self.assertEqual((run / home / "fit.json").read_bytes(), (prior / home / "fit.json").read_bytes())

    def test_continuation_accepts_only_a_run_identifier(self):
        for label in ("", "../20261228-010000", "bad", "C:/20261228-010000", "20261228-010000/"):
            with self.assertRaises(machine.Failed):
                new_game.Continue(label)

    def test_the_walk_records_the_origin_of_the_witness_that_accepted_the_stick(self):
        witness = Opening()
        found = new_game.route(witness, witness.sample, witness.clock, reviewed)
        self.assertEqual((found["epoch"], found["origin_x_mm"], found["origin_y_mm"]), (1, 1080, -2070))
        self.assertGreater(found["walk_tick"], 0)

    def test_continuation_requires_the_reviewed_title_and_loading_before_the_walk(self):
        witness = Opening(failed=False)
        found = new_game.route(witness, witness.sample, witness.clock, reviewed, continuing=True)
        self.assertTrue(found["reviewed_continue"])
        self.assertLess(found["continue_tick"], found["loading_tick"])
        self.assertLess(found["loading_tick"], found["walk_tick"])
        self.assertEqual(found["loading_pages"], [12])
        for pages in ([37, 39], []):
            witness = Opening(failed=False)
            def sample():
                row = witness.sample()
                if row["pages"] == [12]:
                    row["pages"] = pages
                return row
            with self.subTest(pages=pages), self.assertRaises(machine.Failed):
                new_game.route(witness, sample, witness.clock, reviewed, continuing=True)
            self.assertEqual(witness.inputs.count("btn a press 150"), 1)
            self.assertNotIn("stick l 0 0.55", witness.inputs)

    def test_fast_continue_needs_the_exact_first_origin_and_a_live_first_person_view(self):
        # Some checkpoints are in the world before the observer can see a loading page.
        for change in ({}, {"origin_x_mm": 1081}, {"origin_y_mm": None}, {"epoch": 2},
                       {"first_person": False}, {"state": "screen"}, {"origin_x_mm": True}):
            witness = Opening(failed=False)

            def sample():
                row = witness.sample()
                if row["pages"] == [12]:
                    row["pages"] = []
                if row.get("walk_ready"):
                    row.update(state="eyes", first_person=True)
                    row.update(change)
                return row

            with self.subTest(change=change):
                if change:
                    with self.assertRaises(machine.Failed):
                        new_game.route(witness, sample, witness.clock, reviewed, continuing=True, origin=(1080, -2070))
                    self.assertNotIn("stick l 0 0.55", witness.inputs)
                else:
                    proof = new_game.route(witness, sample, witness.clock, reviewed, continuing=True, origin=(1080, -2070))
                    self.assertTrue(proof["reviewed_continue"])
                    self.assertNotIn("loading_tick", proof)
                    self.assertNotIn("loading_pages", proof)
                    self.assertLess(proof["continue_tick"], proof["restored_origin_tick"])
                    self.assertLess(proof["restored_origin_tick"], proof["walk_tick"])
                    self.assertEqual(proof["walk_mm"], 275)

    def test_a_new_anchor_during_the_first_step_invalidates_a_direct_resume(self):
        witness = Opening(failed=False)

        def sample():
            row = witness.sample()
            if row["pages"] == [12]:
                row["pages"] = []
            if row.get("walk_ready"):
                row.update(state="eyes", first_person=True)
                if witness.pushed is not None:
                    row["origin_y_mm"] += 1
            return row

        with self.assertRaisesRegex(machine.Failed, "origin changed"):
            new_game.route(witness, sample, witness.clock, reviewed, continuing=True, origin=(1080, -2070))
        self.assertEqual(witness.inputs[-1], "stick l 0 0")

    def test_only_the_profile_copy_loses_its_old_slots(self):
        with tempfile.TemporaryDirectory() as temporary:
            root = Path(temporary)
            actual = root / "saves"
            run = root / "run"
            home = run / "profile"
            for folder in (actual / "account", home / "Documents/saves/account"):
                folder.mkdir(parents=True)
                (folder / "manualsave0.dat").write_bytes(b"save")
                (folder / "game_settings.cfg").write_bytes(b'"AutoLogin" "0"')
            record = {"game": {"save_dir": str(actual)}}
            with self.assertRaisesRegex(machine.Failed, "separate verified copy"):
                new_game.prepare_copy(run, {"USERPROFILE": root}, record)
            self.assertEqual(new_game.prepare_copy(run, {"USERPROFILE": home}, record), 1)
            self.assertEqual((actual / "account/manualsave0.dat").read_bytes(), b"save")
            self.assertEqual((run / "before-new-game/account/manualsave0.dat").read_bytes(), b"save")
            self.assertEqual((home / "Documents/saves/account/game_settings.cfg").read_bytes(), b'"AutoLogin" "0"')
            self.assertFalse((home / "Documents/saves/account/manualsave0.dat").exists())

    def test_one_title_press_and_one_confirmed_walk_including_flat_return(self):
        witness = Opening()
        new_game.route(witness, witness.sample, witness.clock, reviewed)
        self.assertEqual(witness.inputs, ["choice-01", "btn a press 150", "stick l 0 0.55", "stick l 0 0"])
        self.assertEqual([name for name, good, _ in witness.checks if good], [
            "reviewed choice 1 on pages (37,)", "first controlled walk", "every observed scene failure reached a flat screen"])

    def test_an_unknown_page_gets_no_input(self):
        witness = Opening(extra_page=True)
        with self.assertRaisesRegex(machine.Failed, "unverified choice"):
            new_game.route(witness, witness.sample, witness.clock, reviewed)
        self.assertEqual(witness.inputs, ["choice-01", "btn a press 150", "new-game-waiting"])

    def test_a_displaced_root_is_not_a_walk(self):
        witness = Opening(displaced=True)
        with self.assertRaisesRegex(machine.Failed, "did not give a confirmed walk"):
            new_game.route(witness, witness.sample, witness.clock, reviewed)
        self.assertNotIn("first controlled walk", [name for name, _, _ in witness.checks])

    def test_a_scene_failure_without_a_flat_return_is_reported(self):
        witness = Opening(returned=False)
        new_game.route(witness, witness.sample, witness.clock, reviewed)
        self.assertFalse(witness.checks[-1][1])

    def test_a_flat_counter_cannot_precede_the_failure_it_claims_to_recover(self):
        witness = Opening(early_flat=True)
        with self.assertRaisesRegex(machine.Failed, "flat before its scene failure"):
            new_game.route(witness, witness.sample, witness.clock, reviewed)
        self.assertNotIn("stick l 0 0.55", witness.inputs)

    def test_an_ordinary_opening_does_not_supply_controlled_failure_evidence(self):
        witness = Opening(failed=False)
        result = new_game.route(witness, witness.sample, witness.clock, reviewed)
        self.assertFalse(result["fallback_observed"])
        self.assertNotIn("recovery", result)

    def test_a_controlled_recovery_visit_cannot_walk_when_the_fault_did_not_happen(self):
        witness = Opening(failed=False)
        with self.assertRaisesRegex(machine.Failed, "expected one finished scene interruption"):
            new_game.route(witness, witness.sample, witness.clock, reviewed, require_recovery=True)
        self.assertNotIn("stick l 0 0.55", witness.inputs)

    def test_recovery_counters_and_the_first_person_witness_are_timestamped(self):
        witness = Opening()
        result = new_game.route(witness, witness.sample, witness.clock, reviewed)
        recovery = result.get("recovery")
        self.assertIsInstance(recovery, dict)
        self.assertLessEqual(recovery["failed_tick"], recovery["flat_tick"])
        self.assertLess(recovery["flat_tick"], recovery["eyes_tick"])
        self.assertTrue(result["fallback_observed"])
