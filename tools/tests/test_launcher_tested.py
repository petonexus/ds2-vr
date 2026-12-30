"""The resolution as one choice on the launcher's page, and the mark that says what was seen of it in the headset."""
import json
import re
import sys
import unittest
from pathlib import Path

sys.path[:0] = [str(Path(__file__).resolve().parents[1]), str(Path(__file__).resolve().parent)]
import test_launcher
import test_launcher_advice
import test_launcher_card
import test_launcher_page
from launcher import advice, tested, web

STABLE, FALLS, UNTESTED = "Tested and stable", "Tested with frame drops under load", "Not tested yet"


def player_image():
    """Exercise the production pixel preview with the Player form, separately from the Dev controls."""
    js = (web.PAGE.parent.parent / 'player/player.js').read_text(encoding='utf-8')
    return """
        const needsCheck = false, cancelledHere = false, ratePreview = () => {};
        $('quality').children = Array.from({length:4}, () => ({classList:{toggle(){}}, setAttribute(){}}));
    """ + js[js.index('function lastResolution('):js.index('function calibrationReason(')]


class Table(unittest.TestCase):
    def test_every_row_is_a_choice_of_the_page_with_its_evidence(self):
        self.assertEqual(len({row[:3] for row in tested.ROWS}), len(tested.ROWS))
        for row in tested.ROWS:
            with self.subTest(row[:3]):
                self.assertIn((row.quality, row.scale), advice.STEPS[row.mode] + (("detail", 60),))
                self.assertRegex(row.version, r"^R\d+$")
                self.assertRegex(row.run, rf"^{row.day}-\d{{6}}$")
                self.assertIs(type(row.obs), bool)
                self.assertGreaterEqual(row.minutes * 60, advice.ENOUGH)
                self.assertEqual(row.target, advice.target(row.mode, 90))

    def test_only_what_held_is_called_stable(self):
        for row in tested.ROWS:
            with self.subTest(row[:3]):
                self.assertIn(row.state, tested.STATES)
                if row.state == tested.STATES[0]:  # and he fought and rode in it, which only the record of the session tells
                    self.assertTrue(row.held >= 90 and row.worst >= .8 * row.target, row)

    def test_the_rows_say_what_the_records_kept_here_say(self):
        found = 0
        for row in tested.ROWS:
            if row.run in test_launcher_advice.SESSIONS:
                seen = next(one for one in test_launcher_advice.session(row.run) if (one["mode"], one["quality"], one["scale"]) == row[:3])
                with self.subTest(row[:3]):
                    self.assertAlmostEqual(row.typical, seen["typical"], delta=1)
                    self.assertAlmostEqual(row.minutes, seen["seconds"] / 60, delta=1)
                found += 1
        self.assertGreaterEqual(found, 3)


@unittest.skipUnless(test_launcher_page.NODE, "the script of the page is run with node")
class Page(unittest.TestCase):
    run_page = test_launcher_page.Script.run_page
    said = test_launcher_card.Page.said

    def marks(self, steps, scales=(80, 80), rows=None, sessions=None):
        """`steps` with `mark()`, what the page says of the choice, and `slide(value)`, a hand on the slider that has not let go."""
        state = {**test_launcher_card.page_state(sessions or {}, scales), "tested": rows or tested.shown()}
        return self.said("""
          const mark = () => [element('drawnpixels').textContent + ' → ' + element('eyepixels').textContent,
            element('testedmark').textContent, element('testedmark').className, element('testedhow').textContent];
          const slide = value => { const input = element('picture').children[0].children[1].children[0]; input.value = String(value); input.oninput(); };
          const said = [];""" + steps + "console.log(JSON.stringify(said));", state)

    def test_the_pixels_and_the_mark_follow_the_slider_before_it_is_let_go(self):
        said = self.marks("said.push(mark()); slide(85); said.push(mark()); slide(90); said.push(mark()); said.push(calls.filter(call => call.options?.method === 'POST').length);")
        self.assertEqual(said[0][:3], ["1432 × 1616 → 1792 × 2016", FALLS, "mark falls"])
        self.assertEqual(said[0][3], "R41 · December 26 · OBS on. Typically 30 real pairs/s, dropping to 26 under load. Target 30 pairs/s. "
                                     "Test GPU · RTX 4080 SUPER, 16 GB. Results may vary on other GPUs.")
        self.assertEqual(said[1][:2], ["1520 × 1712 → 1792 × 2016", FALLS])
        self.assertIn("R30 · December 23", said[1][3])
        self.assertEqual(said[2][:3], ["1608 × 1816 → 1792 × 2016", UNTESTED, "mark"])
        self.assertNotIn("Test GPU", said[2][3])
        self.assertEqual(said[3], 0)  # looking at a choice keeps nothing

    def test_both_launchers_agree_with_the_paired_renderer_at_each_output_limit(self):
        # Separate documents: the same IDs in Dev and Player must never share a measurement.
        image = player_image()
        said = self.marks("""
          const player = (() => {
            const $ = id => element('player-' + id), t = en => en;
            const state = {external_ofxr:'off', revision:1, frames:0, picture:1,
                           eye_width:1280, eye_height:1440, drawn_width:1024, drawn_height:1152};
            """ + image + """
            $('forms').dataset.value = '0';
            $('forms').children = [{firstElementChild:{textContent:'Balanced'}}];
            $('bridge').classList = {toggle(){}};
            return (mode, size, pct) => {
              $('frames').value = mode === 'mod' ? '0' : '1';
              $('quality').dataset.value = String(size);
              $('scale').value = String(pct);
              image();
              return ['resolution','drawnpixels','eyepixels','saved-profile','last-resolution'].map(id => $(id).textContent);
            };
          })();
          for (const mode of ['mod', 'none']) {
            element('mode-' + mode).onclick();
            for (const [i, size] of ['light','balanced','detail','standard'].entries()) {
              element('size-' + size).onclick();
              for (let pct=50; pct<=100; pct+=5) {
                slide(pct);
                said.push([mark()[0], ...player(mode, i, pct)]);
              }
            }
          }""")
        expected = []
        for profile in ('Balanced', 'Stereo'):
            for width in (1280, 1536, 1792, 1792 if profile == 'Balanced' else 2048):
                height = width * 9 // 8
                for pct in range(50, 101, 5):
                    # SnapEyeScale rounds the pair down to 16, then rounds its proportional height up to 8.
                    x = width * pct // 800 * 8
                    y = (height * x + 8 * width - 1) // (8 * width) * 8
                    drawn, output = f'{x} × {y}', f'{width} × {height}'
                    # The log stores half the viewport width. The Player labels the whole frame and the per-eye output.
                    expected.append([f'{drawn} → {output}', f'{profile} · Scale {pct}%', drawn, output,
                                     'Saved profile · Quality', 'Last session · rendered frame 2048 × 1152 · output per eye 1280 × 1440'])
        self.assertEqual(said, expected)

    def test_low_scales_describe_the_sharpening_available_in_each_profile(self):
        said = self.marks("""
          const playerNote = (() => {
            const $ = id => element('player-' + id), t = en => en;
            const state = {external_ofxr:'off', revision:1, frames:0, picture:1};
            """ + player_image() + """
            $('bridge').classList = {toggle(){}};
            $('frames').value = '0';
            $('quality').dataset.value = '2';
            return (form, pct) => {
              $('scale').value = String(pct);
              $('forms').dataset.value = String(form);
              image();
              return $('size-note').textContent;
            };
          })();
          for (const [form, pct] of [[0,50],[1,50],[0,55],[1,55],[1,70],[1,75],[2,50]]) {
            picture = form;
            showPixels(pct);
            said.push([element('largerpixels').textContent, playerNote(form, pct)]);
          }""")
        for row, minimum in zip(said, [55, 55, None, 75, 75, None, None], strict=True):
            for words in row:
                if minimum:
                    self.assertIn(f"{minimum}%", words)
                else:
                    self.assertNotRegex(words, r"(55|75)%")

    def test_old_ofxr_is_a_preview_until_migration_is_saved(self):
        image = player_image()
        said = self.marks("""
          for (const pt of [false, true]) {
            const $ = id => element('player-' + pt + '-' + id), t = (en, br) => pt ? br : en;
            const state = {external_ofxr:'off', revision:'old', frames:1, legacy_ofxr:true};
            """ + image + """
            $('bridge').classList = {toggle(){}};
            $('frames').value = '1';
            $('quality').dataset.value = '1';
            $('scale').value = '95';
            const show = () => {
              image();
              said.push(['resolution','drawnpixels','eyepixels','saved-profile','last-resolution'].map(id => $(id).textContent));
            };
            show();
            Object.assign(state, {eye_width:1280, eye_height:1440, drawn_width:1024, drawn_height:1152});
            show();
            Object.assign(state, {legacy_ofxr:false, revision:'saved'});
            show();
          }
        """)
        for at, preview, saved, previous in (
                (0, 'Stereo · Scale 95%', 'Saved profile · Native without Framegen',
                 'Last session · rendered frame 2048 × 1152 · output per eye 1280 × 1440'),
                (3, 'Estéreo · Escala 95%', 'Perfil salvo · Nativo sem Framegen',
                 'Última sessão · quadro renderizado 2048 × 1152 · saída por olho 1280 × 1440')):
            configured = [preview, '1456 × 1640', '1536 × 1728']
            self.assertEqual(said[at:at+3], [[*configured, '', ''], [*configured, '', previous], [*configured, saved, previous]])

    def test_the_page_tells_the_largest_picture_that_the_menu_in_the_game_offers_where_there_is_one(self):
        said = self.marks("""
          const larger = element('largerpixels');
          for (const language of ['en', 'pt-BR']) {
            state.language = language;
            await refresh();
            element('mode-mod').onclick();
            for (const size of ['detail', 'balanced', 'light', 'standard']) {
              element('size-' + size).onclick();
              said.push([larger.hidden, larger.textContent]);
            }
            element('mode-none').onclick();
            said.push(larger.hidden);
          }""")
        # As in ds2::EyePixels. Native generation caps Maximum at Detail.
        for at, words in ((0, 'DLSS can reach {} in Performance and Quality if VRAM allows.'),
                          (5, 'Com VRAM livre, o DLSS pode chegar a {} em Performance e Quality.')):
            sizes = ('2688 × 3024', '2304 × 2592', '1920 × 2160', '2688 × 3024')
            self.assertEqual(said[at:at+4], [[False, words.format(size)] for size in sizes])
            self.assertTrue(said[at+4])  # only the mod's own frames have such sizes

    def test_the_mark_belongs_to_the_kind_and_the_size_too(self):
        said = self.marks("""
          said.push(mark());
          element('mode-none').onclick(); said.push(mark());
          element('size-standard').onclick(); said.push(mark());
          element('mode-mod').onclick(); said.push(mark());
          element('size-balanced').onclick(); said.push(mark());""")
        self.assertEqual([one[1] for one in said], [FALLS, UNTESTED, UNTESTED, FALLS, UNTESTED])
        self.assertIn("30 real pairs/s", said[0][3])
        self.assertEqual([one[0].split(" → ")[1] for one in said], ["1792 × 2016", "1536 × 1728", "2048 × 2304", "1792 × 2016", "1536 × 1728"])

    def test_what_changes_the_game_s_work_is_another_choice(self):
        said = self.marks("""
          said.push(mark());
          element('advancedgraphics').checked = true; element('advancedgraphics').onchange(); said.push(mark());
          element('advancedgraphics').checked = false;
          element('advancedgraphics').onchange(); said.push(mark());
          element('picture-1').onclick(); said.push(mark());""")
        self.assertEqual([one[1] for one in said], [FALLS, UNTESTED, FALLS, UNTESTED])

    def test_evidence_for_balanced_never_promises_the_same_for_other_profiles(self):
        said = self.marks("""
          develop(false);
          said.push(mark());
          for (const value of [1, 2, 0]) { element('picture-' + value).onclick(); said.push(mark()); }""")
        self.assertEqual([one[1] for one in said], [FALLS, UNTESTED, UNTESTED, FALLS])
        self.assertIn("No matching headset measurement", said[2][3])

    def test_the_resolution_stands_above_the_sizes_and_the_scale_that_change_it(self):
        page = web.PAGE.read_text(encoding="utf-8")
        order = [page.index(f'id="{name}"') for name in ("drawnpixels", "eyepixels", "size-light", "picture")]
        self.assertEqual(order, sorted(order))

    def test_a_stable_row_is_told_as_such_and_a_calculated_pace_never_is(self):
        row = {**tested.shown()["rows"][0], "state": "stable", "obs": False}
        said = self.marks("said.push(mark()); slide(100); said.push(mark(), element('heldhow').textContent);",
                          rows={"card": "X", "rows": [row]}, sessions=test_launcher_card.KNOWN)
        self.assertEqual(said[0][1:3], [STABLE, "mark stable"])
        self.assertIn("OBS off", said[0][3])
        self.assertIn("Conservative estimate based on", said[2])
        self.assertEqual(said[1][1], UNTESTED)

    def test_every_word_has_a_portuguese_one_with_the_same_places(self):
        page, copy = web.PAGE.read_text(encoding="utf-8"), json.loads(web.PORTUGUESE.read_text(encoding="utf-8"))
        part = page[page.index("const TESTED"):page.index("let card = null")]
        texts = [text for text in re.findall(r"'((?:[^'\\]|\\.)*)'", part) if re.match(r"[A-Z{].* ", text)]
        self.assertGreaterEqual(len(texts), 8)
        for text in texts:
            with self.subTest(text):
                self.assertEqual(sorted(re.findall(r"\{\w+\}", text)), sorted(re.findall(r"\{\w+\}", copy[text])))
        self.assertEqual([copy[text] for text in (STABLE, FALLS, UNTESTED)],
                         ["Testado e estável", "Testado com quedas de desempenho sob carga", "Ainda não testado"])


class Name(test_launcher.Served):
    def test_the_list_names_the_build_that_would_open_and_then_that_of_the_open_game(self):
        asked = []
        self.launcher.build = lambda: asked.append(1) or "0123abcd"
        test_launcher.write(self.lab / "checklist.json", test_launcher.LIST)
        self.assertEqual([self.state()["checklist"]["title"] for _ in range(3)], [f"{test_launcher.LIST['title']} [0123abcd]"] * 3)
        self.assertEqual(len(asked), 1, "Git is not asked at every look of the page")
        run = "20261218-010203"
        test_launcher.write(self.lab / "evidence/game" / run / "profile/AppData/Local/ds2vr/checklist.json", dict(test_launcher.LIST, title=f"{test_launcher.LIST['title']} [fedcba98]"))
        test_launcher.write(self.lab / "active.json", {"child": {"pid": 5, "run": run}})
        self.assertEqual(self.state()["checklist"]["title"], f"{test_launcher.LIST['title']} [fedcba98]", "another checkout may have opened it")


if __name__ == "__main__":
    unittest.main()
