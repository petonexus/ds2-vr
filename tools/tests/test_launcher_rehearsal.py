import io
import json
import sys
import tempfile
import unittest
from pathlib import Path
from unittest.mock import Mock, patch

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
from launcher import app, web


class Rehearsal(unittest.TestCase):
    def setUp(self):
        tmp = tempfile.TemporaryDirectory()
        self.addCleanup(tmp.cleanup)
        self.lab = Path(tmp.name)
        (self.lab / "fit.json").write_text('{"version":4}', encoding="utf-8")  # select English on every test PC
        self.calls = Mock()
        self.launcher = app.Launcher(self.lab, self.calls, Mock(ours=False))
        # A non-playable fixture keeps refusal coverage independent of which real plans are ready.
        plans = app.rehearsals.catalog()
        plans["unfinished"] = {**plans["wrist"], "id": "unfinished", "ready": False}
        source = patch.object(app.rehearsals, "catalog", return_value=plans)
        self.addCleanup(source.stop)
        source.start()
        self.run = "20261221-040501"
        self.original = self.lab / "checklist.json"
        self.original.write_text('{"title":"Personal","items":[{"id":"mine","text":"Mine","mark":"ok"}]}', encoding="utf-8")
        self.child = {"pid": 17, "created": 123, "run": self.run}
        (self.lab / "active.json").write_text(json.dumps({"child": self.child}), encoding="utf-8")
        active = patch.object(app.machine, "alive", return_value=True)
        self.addCleanup(active.stop)
        active.start()
        self.vr = {"ok": True, "state": "eyes", "pair_path_qpc_hz": 10_000_000, "render_scale_percent": 70,
                   "pair_path": {"xr_session_generation": 2, "latest": {
                       "id": 8, "publication": 3, "submission_ring_id": 8, "submission_publication": 3,
                       "outcome": "stereo", "delivery": "fresh", "native": "two_eyes", "end_frame_return_qpc": 99_000_000,
                       "present_qpc": 98_000_000,
                       "dlss_input_left": 998, "dlss_input_right": 998, "dlss_input_height": 1123,
                       "dlss_output_left": 1536, "dlss_output_right": 1536, "dlss_output_height": 1728,
                       "eye_copy": {"source_width": 1536, "source_height": 1728, "width": 1536, "height": 1728,
                                    "transfer": "srgb_shader", "pixel_matched": True, "detail_percent": 65}}}}
        self.calls.run.side_effect = self.reply
        self.panel = None
        self.choices = {}
        self.selected = None

    def reply(self, *words, **_):
        if words[:3] == ("game", "vr", "status"):
            return self.vr
        if words[:2] == ("game", "status"):
            return {"ok": True, "running": True}
        if words[:4] == ("game", "panel", "list", "rehearsals"):
            index = json.loads(Path(words[4]).read_text(encoding="utf-8"))
            self.choices = {plan["id"]: plan for plan in index["plans"]}
            return self.pick(index["selected"])
        if words[:3] == ("game", "panel", "rehearsal"):
            return self.pick(words[3])
        if words[:2] == ("game", "panel"):
            return {"ok": True, "list": self.panel, "rehearsals": len(self.choices), "rehearsal": self.selected,
                    "language": self.launcher.language(self.run)}
        self.fail(f"unexpected command {words}")

    def pick(self, name):
        self.selected = self.choices.get(name)
        if self.selected:
            self.path = app.rehearsals.kept_path(self.lab, self.selected)
            sheet = app.rehearsals.display(self.path, self.launcher.language(self.run))
            self.panel = {"title": sheet["title"], "items": len(sheet["items"])}
        return {"ok": self.selected is not None}

    def test_current_stereo_sample_is_distinct_from_the_configured_scale(self):
        self.vr["eye_percent"] = 100
        with patch.object(app.time, "perf_counter_ns", return_value=10_000_000_000):
            image = self.launcher.state()["image"]
        self.assertEqual(image["render_scale_percent"], 70)
        self.assertEqual(image.get("eye_percent"), 100)
        self.assertEqual(image["eye_copy"]["detail_percent"], 65)
        self.assertEqual(image["dlss_input_right"], 998)

    def test_eye_percent_is_never_guessed_from_the_saved_scale(self):
        for invalid in (None, 49, 101, True, '100'):
            with self.subTest(invalid):
                self.vr['eye_percent'] = invalid
                image = app.image_status.image_status(self.vr, 10_000_000_000)
                self.assertIsNone(image.get('eye_percent'))
                self.assertEqual(image['render_scale_percent'], 70)

    def test_only_an_explicit_current_pico_limit_explains_a_small_input(self):
        def sample(scale, limit):
            sample = dict(self.vr, eye_percent=scale, pico_limit_percent=limit)
            return app.image_status.image_status(sample, 10_000_000_000)

        for actual in (55, 60, 60.0000038):
            image = sample(actual, 60)
            self.assertEqual(image.get("pico_limit_percent"), 60)
            self.assertEqual((image["eye_percent"], image["render_scale_percent"]), (actual, 70))
        for limit in (None, 0, True, 60.5, '60', -1, 101):
            self.assertNotIn("pico_limit_percent", sample(60, limit))
        self.assertNotIn("pico_limit_percent", sample(80, 60))
        self.assertNotIn("pico_limit_percent", sample(None, 60))
        self.vr.update(eye_percent=60, pico_limit_percent=60)
        self.assertIsNone(app.image_status.image_status(self.vr, 13_000_000_000))

    def test_expired_or_incompatible_samples_do_not_reappear(self):
        with patch.object(app.time, "perf_counter_ns", return_value=30_000_000_000):
            self.assertIsNone(self.launcher.state()["image"])
        self.vr["pair_path"]["latest"]["submission_publication"] = 4
        with patch.object(app.time, "perf_counter_ns", return_value=10_000_000_000):
            self.assertIsNone(self.launcher.state()["image"])

    def test_reselecting_preserves_the_mark_without_touching_the_personal_checklist(self):
        (self.lab / "fit.json").write_text('{"ui_language":1}', encoding="utf-8")
        original = self.original.read_bytes()
        self.assertTrue(self.launcher.load_rehearsal("wrist", "pt-BR", self.run)["ok"])
        words = self.calls.run.call_args.args
        self.assertEqual(words[:4], ("game", "panel", "list", "rehearsals"))
        self.assertEqual(words[5:], ("--pid", "17"))
        path = self.path
        self.assertNotEqual(path, self.original)
        saved = json.loads(path.read_text(encoding="utf-8"))
        saved["items"][0]["mark"] = "ok"
        path.write_text(json.dumps(saved), encoding="utf-8")
        self.assertTrue(self.launcher.load_rehearsal("wrist", "pt-BR", self.run)["ok"])
        self.assertEqual(self.launcher.state()["checklist"]["items"][0]["mark"], "ok")
        self.assertEqual(self.original.read_bytes(), original)

    def test_stale_run_unknown_source_and_pending_plan_cannot_write(self):
        for key, run in (("wrist", "20261220-040501"), ("../../fit", self.run), ("unfinished", self.run)):
            self.assertFalse(self.launcher.load_rehearsal(key, "en", run)["ok"])
        self.assertFalse(any(call.args[:3] == ("game", "panel", "list") for call in self.calls.run.call_args_list))
        self.assertFalse((self.lab / "launcher-rehearsals").exists())

    def test_reopened_panel_can_reload_old_marks_even_with_the_same_game_pid(self):
        self.assertTrue(self.launcher.load_rehearsal("wrist", "en", self.run)["ok"])
        saved = json.loads(self.path.read_text(encoding="utf-8"))
        saved["items"][0]["mark"] = "not ok"
        self.path.write_text(json.dumps(saved), encoding="utf-8")
        item = self.launcher.state()["checklist"]["items"][0]
        self.assertEqual(item["mark"], "not ok")
        self.choices, self.selected = {}, None
        self.panel = {"title": "Personal", "items": 1}
        self.assertIsNone(self.launcher.state()["rehearsal"]["loaded"])
        self.assertEqual(self.launcher.state()["checklist"]["title"], "Personal")
        self.assertTrue(self.launcher.load_rehearsal("wrist", "en", self.run)["ok"])
        self.assertEqual(self.launcher.state()["checklist"]["items"][0], item)

    def test_vr_language_change_reuses_the_loaded_file_and_mark(self):
        self.assertTrue(self.launcher.load_rehearsal("wrist", "en", self.run)["ok"])
        sheet = json.loads(self.path.read_text(encoding="utf-8"))
        self.assertEqual(sheet.get("title_pt_br"), "Pulso, objetivos e carga")
        sheet["items"][0]["mark"] = "ok"
        self.path.write_text(json.dumps(sheet), encoding="utf-8")
        (self.lab / "fit.json").write_text('{"ui_language":1}', encoding="utf-8")
        self.panel["title"] = sheet["title_pt_br"]
        state = self.launcher.state()
        self.assertEqual(state["checklist"]["title"], sheet["title_pt_br"])
        self.assertEqual(state["checklist"]["items"][0]["text"], sheet["items"][0]["text_pt_br"])
        self.assertEqual(state["checklist"]["items"][0]["mark"], "ok")
        self.assertEqual(sum(call.args[:3] == ("game", "panel", "list") for call in self.calls.run.call_args_list), 1)

    def test_this_opening_needs_matching_marks_from_the_started_review_panel(self):
        self.assertTrue(self.launcher.load_rehearsal("review-r45", "en", self.run)["ok"])
        sheet = json.loads(self.path.read_text(encoding="utf-8"))
        sheet["items"][0]["mark"] = "ok"
        sheet["items"][1]["mark"] = "not ok"
        self.path.write_text(json.dumps(sheet), encoding="utf-8")
        saved = self.path.read_bytes()
        selection = dict(self.selected)
        event = dict(id=sheet["items"][0]["id"], mark="ok", at="21:02:03")
        report = self.reply("game", "panel")

        def seen(events, **plan):
            current = dict(report, rehearsal=dict(selection, opening_marks=events) | plan)
            return self.launcher.active_rehearsal(selection, "en", current)

        active = seen([event])
        self.assertEqual(active.get("review_revision"), selection["revision"])
        self.assertEqual(active["items"][0].get("marked_at"), "21:02:03")
        self.assertNotIn("marked_at", active["items"][1])
        self.assertNotIn("marked_at", seen([])["items"][0])
        for stale in (seen([event], revision=2), seen([event], id="wrist"), seen([event, event]),
                      seen([dict(event, id="unknown")]), seen([dict(event, mark="not ok")]),
                      seen([dict(event, at="24:60:00")]), seen([dict(event, at=True)]), seen([None]), seen({})):
            self.assertNotIn("review_revision", stale)
            self.assertFalse(any("marked_at" in row for row in stale["items"]))
        self.assertEqual(saved, self.path.read_bytes())

    def test_review_uses_a_separate_bilingual_plan_and_keeps_previous_approvals_out(self):
        saved = self.original.read_bytes()
        self.assertTrue(self.launcher.load_rehearsal("review-r45", "en", self.run)["ok"])
        self.assertNotEqual(self.path, self.original)
        sheet = json.loads(self.path.read_text(encoding="utf-8"))
        steps = {item["id"]: item for item in sheet["items"]}
        self.assertEqual(set(steps), {"jump-foot", "hologram", "spray-case", "spray-away", "terminal-down",
                                     "terminal-exit", "board-shadow", "leaves", "truck", "rate-120"})
        for step in sheet["items"]:
            self.assertIsNone(step["mark"])
            for field in ("text", "do", "see"):
                for name in (field, field + "_pt_br"):
                    self.assertTrue(step[name].strip())
                    self.assertLessEqual(len(step[name].encode("utf-8")), 200)
                self.assertNotEqual(step[field], step[field + "_pt_br"])
        self.assertIn("Sair", steps["terminal-exit"]["see_pt_br"])
        self.assertIn("100%", steps["spray-case"]["do_pt_br"])
        steps["terminal-down"]["mark"] = "ok"
        self.path.write_text(json.dumps(sheet), encoding="utf-8")
        self.assertEqual(self.original.read_bytes(), saved)
        self.assertEqual(self.launcher.state()["checklist"]["items"],
                         app.rehearsals.display(self.path, "en")["items"])

    def test_prior_language_copies_keep_existing_marks(self):
        plan = app.rehearsals.catalog()["wrist"]
        for language, index in (("en", 0), ("pt-BR", 1)):
            path = app.rehearsals.kept_path(self.lab, plan, language)
            path.parent.mkdir(parents=True)
            sheet = plan[language]
            sheet["items"][index]["mark"] = "ok"
            path.write_text(json.dumps(sheet), encoding="utf-8")
        self.assertTrue(self.launcher.load_rehearsal("wrist", "en", self.run)["ok"])
        self.assertEqual([item["mark"] for item in self.launcher.state()["checklist"]["items"]][:2], ["ok", "ok"])
        self.assertEqual(sum(1 for path in self.path.parent.glob("*/checklist.json") if path.is_file()), 2)

    def test_picking_in_the_visor_updates_the_launcher_without_reinstalling_the_catalog(self):
        self.assertTrue(self.launcher.load_rehearsal("wrist", "en", self.run)["ok"])
        self.assertIn("clarity", self.choices)
        self.assertNotIn("unfinished", self.choices)
        self.assertIn("construction", self.choices)
        self.pick("clarity")
        state = self.launcher.state()
        self.assertEqual(state["rehearsal"]["loaded"]["id"], "clarity")
        self.assertEqual(state["checklist"]["title"], "Image clarity")
        self.assertTrue(self.launcher.load_rehearsal("wrist", "en", self.run)["ok"])
        self.assertEqual(self.calls.run.call_args.args, ("game", "panel", "rehearsal", "wrist", "--pid", "17"))

    def test_headset_start_receives_the_preselected_catalog_after_confirmation(self):
        (self.lab / "active.json").unlink()
        self.calls.run.side_effect = lambda *words: self.prepare_window(words)
        with (patch.object(self.launcher, "needs_hold", return_value=""),
              patch.object(self.launcher, "watch_over"),
              patch.object(self.launcher, "mark")):
            self.assertFalse(self.launcher.open(None, False, rehearsal="unfinished")["ok"])
            self.calls.start.assert_not_called()
            self.assertTrue(self.launcher.open(None, False, rehearsal="wrist")["ok"])
        shelf = json.loads(self.calls.start.call_args.kwargs["rehearsal_catalog"].read_text(encoding="utf-8"))
        self.assertEqual(shelf["selected"], "wrist")
        self.assertIn("clarity", {entry["id"] for entry in shelf["plans"]})

    def prepare_window(self, words):
        self.assertEqual(words[:2], ("game", "window"))
        (self.lab / "window.json").write_text(json.dumps({"words": words[3]}), encoding="utf-8")
        return {"ok": True}

    def test_review_line_uses_the_observed_scale_period_and_submissions_only(self):
        def read(**changes):
            self.vr.update(changes)
            return app.image_status.image_status(self.vr, 10_000_000_000).get("review")

        perf = read(first_person=True, panel=False, picture_form="one_eye", own_frames=True, frame_generation=False,
                    views_sent=1, one_eye=True, picture_whole={"on": True, "refused": False},
                    display_period_ns=8_333_333, eye_percent=85, own_middle="made: what each eye is shown, 2688 x 3024")
        self.assertEqual(perf, dict(profile="Performance", active=True, views=1, hz=120, scale=85))
        # The counters already say one view. The most recent available transfer still belongs to two.
        latest = self.vr["pair_path"]["latest"]
        self.assertEqual(latest["native"], "two_eyes")
        for native in ("two_eyes", "no_input"):
            with self.subTest(native=native), patch.dict(latest, native=native):
                image = app.image_status.image_status(self.vr, 10_000_000_000)
                self.assertEqual(image["review"], perf)
                self.assertNotIn("single_input", image)
                self.assertNotIn("dlss_input_left", image)
                self.assertNotIn("dlss_output_right", image)
        self.assertFalse(read(views_sent=2, one_eye=False)["active"])
        self.assertEqual(app.image_status.image_status(self.vr, 10_000_000_000)["dlss_input_left"], 998)
        self.assertFalse(read(views_sent=1, one_eye=True, picture_whole={"on": False, "refused": True})["active"])
        self.assertIsNone(read(panel=True))
        self.assertIsNone(read(panel=False, first_person=False))
        self.assertIsNone(read(first_person=True, views_sent=0))
        self.assertIsNone(read(views_sent=2, one_eye=False, display_period_ns=0))
        self.assertIsNone(read(display_period_ns=11_111_111, eye_percent=None))
        self.assertIsNone(read(eye_percent=90, frame_generation=True))
        native = read(frame_generation=False, own_frames=False)
        self.assertEqual(native, dict(profile="Native without Framegen", active=True, views=2, hz=90, scale=90))
        balanced = read(own_frames=True, picture_form="sharp", own_middle="made",
                        picture_whole={"on": False, "refused": False})
        self.assertEqual(balanced["profile"], "Balanced")
        self.assertTrue(balanced["active"])
        self.assertFalse(read(picture_form="whole")["active"])
        quality = read(own_middle="made: the whole eye, 2688 x 3024", picture_whole={"on": True, "refused": False})
        self.assertEqual(quality["profile"], "Quality")
        self.assertTrue(quality["active"])

    def test_one_view_uses_only_the_matching_primary_input_and_reports_the_actual_route(self):
        self.vr.update(first_person=True, panel=False, picture_form="one_eye", own_frames=True, frame_generation=False,
                       views_sent=1, one_eye=True, display_period_ns=11_111_111, eye_percent=100,
                       own_middle="made: what each eye is shown, 2688 x 3024",
                       picture_whole=dict(asked=True, on=True, refused=False, build_failed=False, at_chosen_size=False))
        room, path = self.vr["picture_whole"], self.vr["pair_path"]
        latest = path["latest"]
        latest.update(native="one_eye", pose="same_epoch", dlss_output_left=0, dlss_output_right=2688,
                      dlss_output_height=3024, dlss_input_left=0, dlss_input_right=1792, dlss_input_height=2016)
        path.update(measured_input=None, measured_single=dict(eye="right", width=1792, height=2016, present_qpc=98_000_000))

        def read():
            return app.image_status.image_status(self.vr, 10_000_000_000)

        measured = read()
        with patch.object(app, "external_ofxr", return_value=False), patch.object(app.time, "perf_counter_ns", return_value=10_000_000_000):
            wire = json.loads(json.dumps(self.launcher.state()))
        self.assertEqual(wire["image"].get("single_input"), dict(width=1792, height=2016))
        self.assertNotIn("single_input", wire["vr"])
        self.assertEqual(measured.get("single_input"), dict(width=1792, height=2016))
        self.assertNotIn("dlss_input_left", measured)
        self.assertNotIn("dlss_input_right", measured)
        self.assertTrue(measured["review"]["active"])
        for record, change in (
                (latest, dict(pose="wrong_epoch")), (latest, dict(native="no_input")), (latest, dict(dlss_input_left=1792)),
                (path["measured_single"], dict(present_qpc=97_999_999)), (path["measured_single"], dict(eye="left")),
                (path["measured_single"], dict(width=1784)), (path["measured_single"], dict(height=2015)),
                (path, dict(measured_input={"left": 1})), (path, dict(measured_single=None)),
                (self.vr, dict(views_sent=2)), (self.vr, dict(one_eye=False)), (self.vr, dict(own_frames=False)),
                (room, dict(build_failed=True))):
            with self.subTest(change=change), patch.dict(record, change):
                self.assertNotIn("single_input", read())
        self.assertIsNone(app.image_status.image_status(self.vr, 13_000_000_000))

        room.update(on=False, refused=True, at_chosen_size=True)
        self.vr.update(eye_percent=80, own_middle="made")
        latest.update(delivery="reused", dlss_input_left=1432, dlss_input_right=0, dlss_input_height=1616,
                      dlss_output_left=1792, dlss_output_right=0, dlss_output_height=2016)
        path["measured_single"].update(eye="left", width=1432, height=1616)
        measured = read()
        self.assertEqual(measured.get("single_input"), dict(width=1432, height=1616))
        self.assertTrue(measured["review"]["active"])
        self.assertEqual(measured["review"]["profile"], "Performance, no enlargement")
        for record, change in ((room, dict(build_failed=True)), (room, dict(at_chosen_size=False)),
                               (path, dict(measured_single=None))):
            with self.subTest(change=change), patch.dict(record, change):
                self.assertFalse(read()["review"]["active"])

    def test_fresh_submission_cannot_keep_a_frozen_source_or_infer_missing_dlss_values(self):
        last = self.vr["pair_path"]["latest"]
        with patch.object(app.time, "perf_counter_ns", return_value=10_000_000_000):
            last.update(delivery="reused", present_qpc=60_000_000)
            self.assertIsNone(self.launcher.state()["image"])
            last.update(delivery="fresh", present_qpc=98_000_000, native="shared")
            image = self.launcher.state()["image"]
            self.assertEqual(image["eye_copy"]["transfer"], "srgb_shader")
            self.assertNotIn("dlss_input_left", image)
            self.vr["state"] = "screen"
            self.assertIsNone(self.launcher.state()["image"])

    def test_rehearsal_endpoint_requires_token_and_uses_the_active_run(self):
        payload = json.dumps({"id": "wrist", "language": "en", "run": self.run}).encode()
        for token, code in (("incorrect", 403), ("test-token", 200)):
            request = Mock(path="/api/rehearsal", rfile=io.BytesIO(payload),
                           headers={"Content-Length": str(len(payload)), "Host": "127.0.0.1:12000", "X-Launcher-Token": token},
                           server=Mock(host="127.0.0.1:12000", token="test-token", launcher=self.launcher))
            web.Handler.serve(request, "POST")
            if code == 403:
                request.refuse.assert_called_once()
                self.assertIsNone(self.panel)
            else:
                request.reply.assert_called_once_with(200, {"ok": True})
                self.assertEqual(self.panel["title"], "Wrist, objectives and cargo")
