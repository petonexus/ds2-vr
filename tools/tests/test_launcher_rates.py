"""The Dev launcher keeps timing, output dimensions and render scale independent. Games and displays are fakes."""
import json
import re
import sys
import unittest
from pathlib import Path
from unittest import mock

sys.path[:0] = [str(Path(__file__).resolve().parents[1]), str(Path(__file__).resolve().parent)]
import test_launcher
import test_launcher_page
from launcher import advice, app, calls, fit, web


class Rate(test_launcher.Served):
    def setUp(self):
        super().setUp()
        self.enterContext(mock.patch.object(app, "external_ofxr", return_value=False))

    def test_the_counter_is_one_live_sample_even_without_an_external_generation_count(self):
        game = dict(ok=True, running=True)
        sample = dict(fps_original=29, fps_generated=0, fps_submitted=87)
        status = dict(ok=True, state="eyes", pairs_per_second=30, **sample)
        for update, expected in [({}, sample), ({"fps_generated": None}, sample | {"fps_generated": None}),
                                 ({"fps_pair_peak_ms": 125}, sample | {"fps_pair_peak_ms": 125}),
                                 ({"fps_pair_peak_ms": True}, sample), ({"fps_pair_peak_ms": 0}, sample),
                                 ({"fps_pair_peak_ms": 10001}, sample), ({"fps_pair_peak_ms": 10000}, sample | {"fps_pair_peak_ms": 10000}),
                                 ({"fps_pair_peak_ms": 125, "fps_submitted": None}, {}),
                                 ({"state": "screen"}, {}), ({"fps_submitted": None}, {}), ({"fps_original": -1}, {}),
                                 ({"fps_generated": "N/A"}, {}), ({"fps_submitted": True}, {}), ({"fps_generated": 88}, {})]:
            with self.subTest(update), mock.patch.object(self.launcher, "look", return_value=(game, status | update)):
                eyes = self.state()["vr"]
                self.assertEqual({k: v for k, v in eyes.items() if k.startswith("fps_")}, expected)
                self.assertEqual(eyes["pairs_per_second"], 30)
        self.nothing_ran()

    def test_rate_preferences_are_private_to_dev_and_survive_other_controls(self):
        profile = {"version": 4, "preferred_hz": 120, "triple_72": 1, "player_picture": 2}
        test_launcher.write(self.lab / "fit.json", profile)
        original = self.launcher.choice()
        self.assertNotIn("preferred_hz", original)
        self.assertNotIn("triple_72", original)
        pick = {"mode": "mod", "quality": "standard", "picture": 2, "preferred_hz": 72, "triple_72": True}
        self.assertTrue(self.call("POST", "/api/choice", pick)[1]["ok"])
        self.assertLessEqual(pick.items(), self.state()["defaults"].items())
        self.assertTrue(self.launcher.set_choice("none", "light")["ok"])
        self.assertEqual(self.launcher.choice(), pick | {"mode": "none", "quality": "light"})
        self.assertTrue(self.launcher.set_fit("turn_degrees", 30)["ok"])
        self.assertLessEqual(profile.items(), json.loads((self.lab / "fit.json").read_text(encoding="utf-8")).items())
        self.nothing_ran()

    def test_invalid_rate_fields_cannot_change_the_next_launch_or_start_a_session(self):
        pick = {"mode": "mod", "quality": "detail"}
        for key, bad in [("preferred_hz", [True, 72.0, "72", 75, -1, {}, []]), ("triple_72", [1, "1", {}, []])]:
            for item in bad:
                self.assertFalse(self.call("POST", "/api/choice", pick | {key: item})[1]["ok"])
        self.assertFalse((self.lab / "launcher.json").exists())
        for item in [1, True, "yes", {}, []]:
            self.assertFalse(self.open(triple_72=item)["ok"])
        self.assertFalse(self.open(own_frames=True, triple_72=1)["ok"])
        self.nothing_ran()

    def test_only_confirmation_sends_the_requested_factor(self):
        self.assertEqual(self.open(own_frames=True, picture=2, triple_72=True), {"ok": True})
        self.assertTrue(self.calls.triple_72)
        self.assertEqual(self.calls.display, ("standard", 2))

    def test_kept_rate_fields_are_checked_before_showing_them(self):
        test_launcher.write(self.lab / "launcher.json", {"preferred_hz": 75, "triple_72": 1, "quality": "standard"})
        self.assertEqual(self.launcher.choice(), {"mode": "mod", "quality": "standard", "picture": 0})
        kept = {"triple_72": "1", "preferred_hz": 75}
        self.assertFalse(kept.keys() & json.loads(fit.text(fit.values(kept), False, kept)).keys())
        for key in kept:
            self.assertFalse(self.launcher.set_fit(key, 1)["ok"])
        for hz in 72, 80, 90, 120:
            kept = {"triple_72": 1, "preferred_hz": hz}
            self.assertLessEqual(kept.items(), json.loads(fit.text(fit.values(kept), False, kept)).items())


class Child(test_launcher.Folder):
    def test_a_previous_triple_cannot_leak_into_any_other_opening(self):
        commands = calls.Calls()
        commands.env["DS2VR_TRIPLE_72"] = "1"
        for own, triple, wanted in [(True, True, "1"), (True, False, None), (False, False, None), (False, True, None)]:
            with mock.patch.object(calls.subprocess, "Popen") as popen:
                commands.start("game", "open", "--headset", log=self.root / "out", own_frames=own, triple_72=triple)
            env = popen.call_args.kwargs["env"]
            self.assertEqual(env.get("DS2VR_TRIPLE_72"), wanted)
        self.assertEqual(commands.env["DS2VR_TRIPLE_72"], "1")

    def test_observed_72_hz_targets_stay_distinct_even_in_the_same_session(self):
        row = {"state": "eyes", "own_frames": True, "eye_height": 2016, "render_scale_percent": 80,
               "card": {"busy_percent": 80, "used_mb": 10000, "total_mb": 16000}}
        data = []
        for hz, target in ((72, 24), (72, 36), (80, 27), (90, 30), (120, 30)):
            for _ in range(85):
                data.append(json.dumps({**row, "at": len(data) * 2, "display_period_ns": round(1e9 / hz),
                                        "pair_limit_hz": target, "pairs_per_second": min(target, 24)}))
        observations = advice.read(data)
        self.assertEqual([(o["hz"], o["target"]) for o in observations],
                         [(72, 24), (72, 36), (80, 26.7), (90, 30), (120, 30)])
        held = advice.held({"20261228-111111": observations}, "mod", "light", 65)
        self.assertEqual((held["hz"], held["target"]), (72, 24))


class ImageLabels(unittest.TestCase):
    def test_the_same_extent_fields_serve_fsr_and_dlss(self):
        # The legacy field names do not identify which upscaler actually rendered the pair.
        web = test_launcher_page.web
        labels = re.findall(r'<dt data-copy>([^<]+)</dt>\s*<dd id="dlss(?:input|output)">', web.PAGE.read_text(encoding="utf-8"))
        pt = json.loads(web.PORTUGUESE.read_text(encoding="utf-8"))
        self.assertEqual(len(labels), 2)
        for label in labels:
            for text in (label, pt[label]):
                self.assertNotRegex(text.upper(), r"DLSS|FSR")


@unittest.skipUnless(test_launcher_page.NODE, "the script of the page is run with node")
class Page(unittest.TestCase):
    run_page = test_launcher_page.Script.run_page

    def test_a_temporary_pico_limit_keeps_the_choice_and_the_measured_input_visible(self):
        rows = self.run_page("""
          const rows = [];
          for (const language of ['pt-BR','en']) {
            state.language = language;
            state.image = {age_ms:50, expires_ms:3000, delivery:'fresh', render_scale_percent:80, eye_percent:60,
              pico_limit_percent:60, dlss_input_left:1072, dlss_input_right:1072, dlss_input_height:1208};
            await refresh();
            const visible = element('measured').textContent;
            delete state.image.pico_limit_percent;
            await refresh();
            const manual = element('measured').textContent;
            state.image.pico_limit_percent = 60;
            await refresh();
            const saved = element('renderscale').textContent;
            expireImage(performance.now() + 4000);
            rows.push([saved, visible, manual, element('measured').hidden]);
          }
          console.log(JSON.stringify(rows));""")
        for (saved, visible, manual, expired), words in zip(rows, ('Limite temporário do PICO', 'Temporary PICO limit'), strict=True):
            self.assertEqual(saved, '80%')
            self.assertIn(words + ' · 60%', visible)
            self.assertIn('1072 × 1208', visible)
            self.assertIn('60%', manual)
            self.assertNotIn('PICO', manual)
            self.assertTrue(expired)

    def test_the_optional_counter_supplements_the_live_pair_rate_without_a_false_total(self):
        samples = self.run_page("""
          const rows = [];
          for (const [language, generated, original] of [['en', 80, 30], ['pt-BR', 0, 29], ['en', null, 29],
                                                        ['pt-BR', 80, 30], ['pt-BR', 60, null], ['pt-BR', undefined]]) {
            state.language = language;
            state.game = {running:true};
            state.vr = {state:'eyes', pairs_per_second:31, pair_limit_hz:30};
            if (generated !== undefined) Object.assign(state.vr, {fps_original:original, fps_generated:generated, fps_submitted:90});
            await refresh();
            rows.push([element('pairs').textContent, element('fps-extra').textContent, element('fps-extra').hidden]);
          }
          console.log(JSON.stringify(rows));""")
        self.assertEqual(samples, [
            ["30.0 (target 30)", "80 generated out of 90 FPS submitted", False],
            ["29,0 (alvo 30)", "0 gerados de 90 FPS enviados", False],
            ["29.0 (target 30)", "Generated -- · Submitted 90 FPS", False],
            ["30,0 (alvo 30)", "80 gerados de 90 FPS enviados", False],
            ["31,0 (alvo 30)", "", True],
            ["31,0 (alvo 30)", "", True],
        ])

    def test_the_peak_is_a_pair_interval_and_clears_with_the_counter(self):
        samples = self.run_page("""
          const rows = [];
          for (const [language, peak, original] of [['en', 125, 36], ['pt-BR', 28, 36], ['pt-BR', 10000, 8], ['en', 110, null]]) {
            state.language = language;
            state.game = {running:true};
            state.vr = {state:'eyes', fps_original:original, fps_generated:null, fps_submitted:72, fps_pair_peak_ms:peak};
            await refresh();
            rows.push(element('fps-extra').textContent);
          }
          console.log(JSON.stringify(rows));""")
        self.assertEqual(samples, [
            "Generated -- · Submitted 72 FPS · Peak pair gap 125 ms",
            "Gerados -- · Enviados 72 FPS · Pico entre pares 28 ms",
            "Gerados -- · Enviados 72 FPS · Pico entre pares 10 s+",
            "",
        ])

    def test_only_compatible_factors_and_the_next_launch_target_are_shown(self):
        choices = self.run_page("""
          const hz = element('preferred-hz'), factor = element('multiplier'), report = [];
          for (const value of [72, 80, 90, 120, 0]) {
            hz.value = String(value);
            await hz.onchange();
            report.push([element('rate-summary').textContent, factor.children.map(o => o.value), factor.disabled,
                         element('quality').value, element('size-standard').hidden, element('size-detail').className]);
          }
          console.log(JSON.stringify([report, sent(), calls.filter(c => c.path === '/api/fit').length]));
        """, defaults={"quality": "standard"})
        self.assertEqual(choices[1:], [[], 0])
        for actual, summary, options in zip(choices[0], ["72 Hz · 36 pairs/s × 2", "80 Hz · ≈ 26.7 pairs/s × 3",
                                                          "90 Hz · 30 pairs/s × 3", "120 Hz · 30 pairs/s × 4", "Automatic"],
                                             [["2", "3"], ["3"], ["3"], ["4"], ["0"]], strict=True):
            self.assertIn(summary, actual[0])
            self.assertEqual(actual[1:], [options, len(options) == 1, "standard", True, "tile on"])

    def test_economy_never_changes_the_profile_or_the_no_generator_mode(self):
        said = self.run_page("""
          const factor = element('multiplier');
          factor.value = '3';
          await factor.onchange();
          const posts = () => calls.filter(c => c.path === '/api/choice').map(c => JSON.parse(c.options.body));
          const start = [element('rate-summary').textContent, element('rate-warning').hidden,
                         element('nextmode').textContent, posts()[0]];
          state.language = 'pt-BR';
          await refresh();
          element('begin').onclick();
          const asking = element('ask').textContent;
          await element('mode-none').onclick();
          await element('confirm').onclick();
          const off = [element('native-rate').hidden, element('size-standard').hidden, element('size-standard').className];
          element('begin').onclick();
          await element('confirm').onclick();
          await element('mode-mod').onclick();
          console.log(JSON.stringify([start, asking, off, sent(), element('rate-summary').textContent]));
        """, defaults={"quality": "standard", "picture": 2, "preferred_hz": 72})
        self.assertIn("72 Hz · 24 pairs/s × 3", said[0][0])
        self.assertFalse(said[0][1])
        self.assertIn("Performance", said[0][2])
        self.assertIn("Detail", said[0][2])
        self.assertEqual(said[0][3], {"quality": "standard", "preferred_hz": 72, "triple_72": True})
        self.assertIn("72 Hz", said[1])
        self.assertIn("24 pares/s", said[1])
        self.assertEqual(said[2], [True, False, "tile on"])
        self.assertTrue(said[3][0]["triple_72"])
        self.assertEqual(said[3][0]["picture"], 2)
        self.assertNotIn("triple_72", said[3][1])
        self.assertNotIn("own_frames", said[3][1])
        self.assertIn("72 Hz · 24 pares/s × 3", said[4])

    def test_quick_changes_keep_the_latest_rate_even_when_a_previous_request_is_slow(self):
        said = self.run_page("""
          const firstFetch = fetch, delivered = [];
          global.fetch = async (path, options) => {
            if (path === '/api/choice') {
              const body = JSON.parse(options.body);
              if (!body.triple_72) await new Promise(done => setTimeout(done, 30));
              delivered.push([body.preferred_hz, body.triple_72]);
            }
            return firstFetch(path, options);
          };
          element('preferred-hz').value = '72';
          const first = element('preferred-hz').onchange();
          element('multiplier').value = '3';
          const second = element('multiplier').onchange();
          await Promise.all([first, second]);
          console.log(JSON.stringify(delivered));
        """)
        self.assertEqual(said, [[72, False], [72, True]])

    def test_80_hz_accepts_rounded_telemetry_and_rejects_a_different_target(self):
        said = self.run_page("""
          const seen = {mode:'mod', hz:80, target:26.7, day:'20261226', scale:80, quality:'detail',
                        typical:26.3, slowest:23.4};
          state.advice = {args:{}, seen, why:'Test message'};
          state.language = 'pt-BR';
          await refresh();
          const shown = [element('advice').textContent, element('rate-summary').textContent];
          state.advice.seen.target = 24;
          await refresh();
          console.log(JSON.stringify([shown, element('advice').textContent]));
        """, defaults={"preferred_hz": 80})
        self.assertEqual(said[0], ["Test message", "Meta · 80 Hz · ≈ 26,7 pares/s × 3"])
        self.assertNotEqual(said[1], "Test message")

    def test_economy_follows_the_next_runtime_even_if_the_previous_reading_was_different(self):
        for enabled in (False, True):
            with self.subTest(enabled=enabled):
                report, launches = self.run_page("""
                  const report = [];
                  const preview = async hz => {
                    state.image = hz ? {review:{hz},age_ms:0} : null;
                    await refresh();
                    element('begin').onclick();
                    report.push([element('rate-summary').textContent,element('rate-warning').hidden,
                                 element('ask').textContent]);
                    await element('confirm').onclick();
                  };
                  for (const hz of [90,120,0,100,72]) await preview(hz);
                  await element('mode-none').onclick();
                  await preview(72);
                  console.log(JSON.stringify([report,sent()]));
                """, defaults={"preferred_hz": 0, "triple_72": enabled})
                self.assertEqual(len(launches), 6)
                for reading, (summary, hidden, message), opening in zip(
                        ("90 Hz", "120 Hz", "Automatic", "Automatic", "72 Hz"), report[:5], launches[:5], strict=True):
                    economy_shown = enabled and reading == "72 Hz"
                    self.assertIn(reading, summary)
                    self.assertEqual("24 pairs/s" in summary, economy_shown)
                    self.assertEqual("Economy at 72 Hz" in message, economy_shown)
                    self.assertEqual(hidden, not economy_shown)
                    self.assertTrue(opening["own_frames"])
                    self.assertNotIn("preferred_hz", opening)
                    if enabled:
                        self.assertTrue(opening["triple_72"])
                    else:
                        self.assertNotIn("triple_72", opening)
                self.assertNotIn("Economy at 72 Hz", report[-1][2])
                self.assertNotIn("triple_72", launches[-1])
                self.assertNotIn("own_frames", launches[-1])

    def test_a_missing_or_unlisted_reading_does_not_assume_an_unsupported_factor(self):
        said = self.run_page("""
          state.image = {review: {hz: 100}, age_ms: 0};
          await refresh();
          const result = [element('rate-summary').textContent, element('multiplier').disabled];
          element('begin').onclick();
          await element('confirm').onclick();
          console.log(JSON.stringify([result, sent()[0]]));
        """, defaults={"triple_72": True})
        self.assertEqual(said[0], ["Target · Automatic", True])
        self.assertTrue(said[1]["triple_72"])  # Only the actual 72 Hz runtime can use this preference.
        self.assertNotIn("preferred_hz", said[1])

    def test_a_rate_hint_and_a_headset_reading_never_replace_each_other(self):
        said = self.run_page("""
          state.image = {review: {hz: 90}, age_ms: 0};
          await refresh();
          const previous = [element('rate-summary').textContent, element('rate-hint').textContent,
                            element('testedmark').textContent, element('heldpairs').textContent];
          await element('scale-50').onclick();
          element('preferred-hz').value = '0';
          await element('preferred-hz').onchange();
          element('begin').onclick();
          await element('confirm').onclick();
          console.log(JSON.stringify([previous, element('rate-summary').textContent, sent()[0],
            calls.filter(c => c.path === '/api/fit').map(c => JSON.parse(c.options.body))]));
        """, defaults={"preferred_hz": 120, "triple_72": True}, setup="""
          state.advice = {why:'', args:{}, held:{mod:{detail:{80:{pairs:30, target:30, hz:90, day:'20261226', how:'measured'}}}}};
          state.tested = {rows:[{mode:'mod',quality:'detail',scale:80,state:'stable',target:30,day:'20261226'}]};
          state.fit = {locked:false,settings:[{key:'own_render_scale_percent', value:80, unit:'%', least:50, most:100,
                       step:5, label:'Render scale', hint:'', decimals:0}]};
        """)
        self.assertIn("120 Hz · 30 pairs/s × 4", said[0][0])
        self.assertIn("90 Hz", said[0][1])
        self.assertIn("120 Hz", said[0][1])
        self.assertEqual(said[0][2:], ["Not tested yet", "–"])
        self.assertIn("90 Hz · 30 pairs/s × 3", said[1])
        self.assertTrue(said[2]["triple_72"])
        self.assertNotIn("preferred_hz", said[2])
        self.assertEqual(said[3], [{"key": "own_render_scale_percent", "value": 50}])


if __name__ == "__main__":
    unittest.main()
