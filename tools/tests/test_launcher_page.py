"""The script of the page, run with node against a stand-in for the parts of the document it uses: what a click does."""
import contextlib
import io
import json
import re
import shutil
import subprocess
import sys
import tempfile
import unittest
from html.parser import HTMLParser
from pathlib import Path
from types import SimpleNamespace
from unittest import mock

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
from commands import launcher as launcher_command
import machine
from launcher import fit, web

NODE = shutil.which("node")

HARNESS = r"""
const calls = [], elements = {};
const element = id => elements[id] ||= {id, value: '', checked: false, textContent: '', hidden: false, disabled: false, className: '', dataset: {},
  onclick: null, scrollTop: 0, scrollHeight: 0, clientHeight: 0, children: [], focus() { document.activeElement = this; },
  replaceChildren(...nodes) { this.children = nodes; }, append(...nodes) { this.children.push(...nodes); },
  setAttribute(name, value) { this[name] = value; }};
const find = (node, test) => [node, ...(node.children || []).flatMap(child => find(child, test))].filter(node => node.tag !== undefined && test(node));
const state = {busy: '', scenes: ['interior', 'slope'], game: null, vr: null, output: [], checklist: null, recording: false,
  notice: '', hold: '', development: true};
element('begin').textContent = 'Open in the headset';
element('scene').dataset.copyAria = 'Scene';
element('quality').value = 'detail';
element('i-check').namespaceURI = 'http://www.w3.org/2000/svg';
global.document = {querySelector: () => ({content: 'token'}), getElementById: element, documentElement: {}, body: {className: ''},
  querySelectorAll: selector => selector === '[data-copy]' ? [element('begin')] : [element('scene')],
  createElementNS: (ns, tag) => {
    if (ns !== element('i-check').namespaceURI) throw Error('wrong SVG namespace');
    return document.createElement(tag);
  },
  createElement: tag => ({tag, className: '', textContent: '', value: '', children: [],
    append(...nodes) { this.children.push(...nodes); }, replaceChildren() {}, setAttribute(name, value) { this[name] = value; }})};
global.fetch = async (path, options) => { calls.push({path, options}); return {ok: true, json: async () => path === '/api/state' ? state : {ok: true}}; };
global.setInterval = () => 0;
const sent = () => calls.filter(call => call.path === '/api/open').map(call => JSON.parse(call.options.body));
"""


class LocalChoices(unittest.TestCase):
    def test_a_reload_can_cancel_the_previous_pages_status_poll(self):
        for failure in (ConnectionAbortedError, BrokenPipeError, ConnectionResetError):
            for step in (0, 1):
                handler = mock.Mock(close_connection=False)
                (handler.end_headers if step == 0 else handler.wfile.write).side_effect = failure
                web.Handler.reply(handler, 200, {"ok": True})
                self.assertTrue(handler.close_connection)
                self.assertEqual(handler.wfile.write.call_count, step)

    def test_tests_window_adds_only_a_local_fragment_and_refuses_an_unknown_mode(self):
        server = SimpleNamespace(host="127.0.0.1:5555", serve_forever=mock.Mock(), server_close=mock.Mock())
        with mock.patch.object(machine, "local_settings", return_value={"lab_dir": "unused"}), \
                mock.patch.object(launcher_command.web, "make", return_value=server) as build, \
                mock.patch.object(launcher_command, "show") as shown, contextlib.redirect_stdout(io.StringIO()):
            with self.assertRaises(machine.Failed):
                launcher_command.run("--open")
            build.assert_not_called()
            self.assertEqual(launcher_command.run("--tests"), 0)
        shown.assert_called_once_with("http://127.0.0.1:5555/#tests")
        server.server_close.assert_called_once()

    def test_only_portuguese_windows_defaults_to_portuguese(self):
        for language, expected in ((0x0416, "pt-BR"), (0x0816, "pt-BR"), (0x0409, "en"),
                                   (0x0411, "en"), (0x040C, "en"), (0, "en")):
            with self.subTest(language), tempfile.TemporaryDirectory() as folder, web.make({"lab_dir": folder}) as server:
                with mock.patch("ctypes.windll.kernel32.GetUserDefaultUILanguage", return_value=language):
                    launcher = server.launcher
                    self.assertEqual(launcher.language(), expected)
                    self.assertTrue(launcher.set_fit("ui_language", 0)["ok"])
                    self.assertEqual(launcher.language(), "en")
                    self.assertTrue(launcher.set_fit("ui_language", 1)["ok"])
                    self.assertEqual(launcher.language(), "pt-BR")

    @mock.patch("ctypes.windll.kernel32.GetUserDefaultUILanguage", return_value=0x0409)
    def test_language_follows_saved_fit_and_then_the_running_vr_profile(self, _windows_language):
        with tempfile.TemporaryDirectory() as folder, web.make({"lab_dir": folder}) as server:
            launcher, lab = server.launcher, Path(folder)
            self.assertEqual(launcher.state()["language"], "en")
            (lab / "fit.json").write_text('{"ui_language":1}', encoding="utf-8")
            self.assertEqual(launcher.state()["language"], "pt-BR")
            run = "20261218-010203"
            profile = lab / "evidence" / "game" / run / "profile/AppData/Local/ds2vr/fit.json"
            profile.parent.mkdir(parents=True)
            profile.write_text('{"version":1}', encoding="utf-8")
            self.assertEqual(launcher.language(run), "en")
            profile.write_text('{"ui_language":1}', encoding="utf-8")
            self.assertEqual(launcher.language(run), "pt-BR")
            (lab / "evidence" / "fit.json").write_text('{"ui_language":0}', encoding="utf-8")
            self.assertEqual(launcher.language(".."), "pt-BR")

    def test_only_a_known_scene_and_a_boolean_can_be_preselected(self):
        with tempfile.TemporaryDirectory() as lab:
            path = Path(lab) / "scenes/open-ground/scene.json"
            path.parent.mkdir(parents=True)
            path.write_text("{}", encoding="utf-8")
            for options, scene, half in [({}, None, False),
                                         ({"launcher_scene": "absent", "launcher_half_rate": "false"}, None, False),
                                         ({"launcher_scene": "open-ground", "launcher_half_rate": True}, "open-ground", True)]:
                with self.subTest(options=options), web.make({"lab_dir": lab, **options}) as server:
                    state = server.launcher.state()
                    self.assertEqual(state["defaults"], {"scene": scene, "half_rate": half, "mode": "mod", "quality": None, "picture": 0})
                    self.assertIsNone(server.launcher.process)


class Parts(HTMLParser):
    """The ids of the page: `inside` those that only stand in a part for development, `plain` the others."""
    VOID = {"input", "meta", "link", "path", "br"}

    def __init__(self):
        super().__init__()
        self.open, self.inside, self.plain = [], set(), set()

    def handle_starttag(self, tag, attrs):
        attrs = dict(attrs)
        hidden = "dev" in (attrs.get("class") or "").split() or any(self.open)
        if "id" in attrs:
            (self.inside if hidden else self.plain).add(attrs["id"])
        if tag not in self.VOID:
            self.open.append(hidden)

    def handle_endtag(self, tag):
        if tag not in self.VOID:
            self.open.pop()


class Look(unittest.TestCase):
    def test_what_only_the_tests_of_the_mod_need_is_marked_as_development(self):
        parts = Parts()
        parts.feed(web.PAGE.read_text(encoding="utf-8"))
        self.assertEqual(parts.open, [])
        self.assertLessEqual({"scene", "rehearsal", "loadrehearsal", "pairs", "memory", "faults", "items", "tally", "version",
                              "dlssinput", "output"}, parts.inside)
        self.assertLessEqual({"vr", "why", "size-detail", "picture-0", "picture-1", "picture-2", "mode-mod", "mode-none", "ofxrstate", "obs", "obsstate", "memorynote", "development", "settings", "ask",
                              "message", "notice", "hold", "busy", "begin", "close"}, parts.plain)

    def test_the_colours_are_those_of_the_panel_in_the_headset(self):
        look, render = web.LOOK.read_text(encoding="utf-8"), Path(__file__).resolve().parents[2] / "src/render"
        panel = "".join((render / name).read_text(encoding="utf-8") for name in ("panel_ui.cpp", "panel_look.inl"))
        for name, ours in (("kDeep", "deep"), ("kTealLine", "rim"), ("kCyan", "cyan"), ("kPlate", "plate")):
            with self.subTest(name):
                colour = re.search(rf"\b{name} = IM_COL32\((\w+), (\w+), (\w+),", panel).groups()
                self.assertIn(f"--{ours}: #" + "".join(f"{int(part, 0):02x}" for part in colour) + ";", look)

    def test_every_text_of_the_page_has_a_portuguese_one(self):
        page, copy = web.PAGE.read_text(encoding="utf-8"), json.loads(web.PORTUGUESE.read_text(encoding="utf-8"))
        texts = {" ".join(text.split()) for text in re.findall(r"<[^>]*\bdata-copy[^>-]*>([^<]+)<", page)}
        self.assertGreater(len(texts), 40)
        self.assertEqual(texts - copy.keys(), set())

    def test_every_size_says_in_one_line_what_he_gets_and_for_which_card(self):
        # 23 December, 7:16: he could not tell "Detail", "Sharp" and "automatic limit" apart.
        page, copy = web.PAGE.read_text(encoding="utf-8"), json.loads(web.PORTUGUESE.read_text(encoding="utf-8"))
        rows = re.findall(r'<button class="tile[^>]*id="size-\w+">(.*?)</button>', page)
        self.assertEqual(len(rows), 4)
        seen = set()
        for row in rows:
            name, line = re.findall(r"data-copy>([^<]+)<", row)
            self.assertRegex(row, r"\d{4} × \d{4}")
            for text, word in ((line, "card"), (copy[line], "placa")):
                self.assertIn(word, text)
                self.assertLess(len(text), 125)
                self.assertNotIn(text.split(".")[0], seen)
                seen.add(text.split(".")[0])
            seen |= {name, copy[name]}
        self.assertEqual(len(seen), 16)
        self.assertNotIn("automatic limit", page)


@unittest.skipUnless(NODE, "the script of the page is run with node")
class Script(unittest.TestCase):
    def run_page(self, steps, *, defaults=None, setup=""):
        script = re.search(r"<script>(.*?)</script>", web.PAGE.read_text(encoding="utf-8"), re.S)[1]
        copy = json.loads(web.PORTUGUESE.read_text(encoding="utf-8"))
        script = script.replace("/*PORTUGUESE*/", json.dumps(copy)[1:-1])
        done = subprocess.run([NODE, "-"], input=HARNESS + "state.defaults = " + json.dumps(defaults) + ";\n" + setup + "\n" + script + "\n(async () => {\nawait new Promise(done => setTimeout(done, 20));\n" + steps + "\n})();",
                              capture_output=True, text=True, encoding="utf-8", timeout=30)
        self.assertEqual(done.returncode, 0, done.stderr)
        return json.loads(done.stdout.strip().splitlines()[-1])

    def test_native_framegen_is_chosen_and_each_other_kind_is_one_click_away(self):
        said = self.run_page("""
          const lit = names => names.filter(name => element(name).className === 'tile on').join();
          const now = () => [lit(MODES.map(name => 'mode-' + name)), element('quality').value, element('mostsize').textContent, element('halfrow').hidden];
          const open = async () => {
            element('begin').onclick();
            await element('confirm').onclick();
            const {own_frames, picture, quality, half_rate} = sent().at(-1);
            return [own_frames ?? false, picture ?? null, quality, half_rate];
          };
          const said = [now(), await open()];
          for (const name of ['none', 'mod']) {
            await element('mode-' + name).onclick();
            said.push(now(), await open());
          }
          console.log(JSON.stringify([said, calls.filter(call => call.path === '/api/choice').map(call => JSON.parse(call.options.body))]));""",
                             defaults={"half_rate": True}, setup="state.ofxr = {available: true, direct: true};")
        own = [["mode-mod", "detail", "1792 × 2016", True], [True, 0, "detail", False]]
        self.assertEqual(said[0], own + [["mode-none", "balanced", "2048 × 2304", False], [False, None, "balanced", True]] + own)
        self.assertEqual(said[1], [{"mode": "none", "quality": "balanced"}, {"mode": "mod", "quality": "detail"}])

    def test_what_he_picked_last_comes_before_the_standard(self):
        steps = """
          const lit = names => names.filter(name => element(name).className === 'tile on').join();
          const now = () => [lit(MODES.map(name => 'mode-' + name)), lit(SIZES.map(name => 'size-' + name))];
          const first = now();
          await element('size-light').onclick();
          await refresh();
          console.log(JSON.stringify([first, now(), calls.filter(call => call.path === '/api/choice').map(call => JSON.parse(call.options.body))]));"""
        for kept, expected in [({"mode": "none", "quality": "balanced"}, ["mode-none", "size-balanced"]),
                               ({"mode": "none", "quality": "standard"}, ["mode-none", "size-standard"]),
                               ({"mode": "mod", "quality": None, "one_eye": False}, ["mode-mod", "size-detail"]), ({}, ["mode-mod", "size-detail"])]:
            with self.subTest(kept):
                said = self.run_page(steps, defaults=kept, setup="state.ofxr = {available: true, direct: true};")
                self.assertEqual(said, [expected, [expected[0], "size-light"], [{"quality": "light"}]])

    def test_tests_shortcut_previews_the_current_review_without_loading_or_replacing_a_choice(self):
        result = self.run_page("""
          global.location = {hash:'#tests'};
          state.rehearsal = {run:null, plans:[
            {id:'play',revision:1,ready:true,title:'Play',scenes:[],items:[]},
            {id:'review-r45',revision:1,ready:true,title:'R45',scenes:[],items:[{text:'Jump'}]}]};
          await refresh();
          const preview = [element('rehearsal').value, element('rehearsalsteps').children[0]?.textContent];
          element('rehearsal').value = 'play';
          element('rehearsal').onchange();
          state.language = 'pt-BR';
          await refresh();
          console.log(JSON.stringify([preview,element('rehearsal').value,calls.filter(c=>c.options?.method==='POST').length]));""")
        self.assertEqual(result, [["review-r45", "Jump"], "play", 0])

    def test_tests_shortcut_starts_one_play_session_only_after_confirmation(self):
        result = self.run_page("""
          global.location = {hash:'#tests'};
          state.rehearsal = {run:null,plans:[
            {id:'clarity',ready:true,title:'Clarity',scenes:[],items:[]},
            {id:'play',ready:true,title:'Play',scenes:[],items:[{text:'Play normally.'}]}]};
          await refresh();
          const first = [element('rehearsal').value,element('quality').value,sent().length];
          element('begin').onclick();
          const before = sent().length;
          await element('confirm').onclick();
          element('quality').value = 'light';
          element('rehearsal').value = 'clarity';
          state.language = 'pt-BR';
          await refresh();
          console.log(JSON.stringify([first,before,sent().length,sent()[0].rehearsal,sent()[0].quality,
            element('quality').value,element('rehearsal').value]));""")
        self.assertEqual(result, [["play", "detail", 0], 0, 1, "play", "detail", "light", "clarity"])

    def test_tests_shortcut_falls_back_to_clarity_without_overriding_a_running_sheet(self):
        result = self.run_page("""
          global.location = {hash:'#tests'};
          state.language = 'pt-BR';
          state.rehearsal = {run:null, plans:[
            {id:'clarity', ready:true, title:'Nitidez', scenes:['slope'], items:[{text:'Verifique o horizonte.'}]},
            {id:'tools', ready:true, title:'Ferramentas', scenes:[], items:[{text:'A'},{text:'B'}]},
            {id:'old', ready:false, title:'Old', scenes:[], items:[]}]};
          await refresh();
          const start = [element('rehearsal').value, element('rehearsalcount').textContent,
                         element('rehearsalsteps').children.map(row => row.textContent)];
          element('rehearsal').value = '';
          element('rehearsal').onchange();
          state.language = 'en';
          await refresh();
          console.log(JSON.stringify([start, element('rehearsal').value, sent(),
            calls.filter(call => call.path === '/api/rehearsal').length]));""")
        self.assertEqual(result, [["clarity", "2 roteiros com 3 etapas", ["Verifique o horizonte."]], "", [], 0])
        active = self.run_page("""
          global.location = {hash:'#tests'};
          state.rehearsal = {run:'run', loaded:{id:'tools',revision:1}, plans:[
            {id:'review-r45',revision:1,ready:true,title:'R45',scenes:[],items:[]},
            {id:'play',revision:1,ready:true,title:'Play',scenes:[],items:[]},
            {id:'clarity',revision:1,ready:true,title:'Clarity',scenes:[],items:[]},
            {id:'tools',revision:1,ready:true,title:'Tools',scenes:[],items:[]}]};
          await refresh();
          console.log(JSON.stringify([element('rehearsal').value, element('quality').value]));""")
        self.assertEqual(active, ["tools", "detail"])

    def test_language_updates_the_page_and_pending_confirmation_without_changing_the_request(self):
        said = self.run_page("""
          element('scene').value = 'slope';
          element('quality').value = 'detail';
          element('begin').onclick();
          state.language = 'pt-BR';
          state.vr = {state:'eyes', pairs_per_second:43.5, pair_limit_hz:45};
          await refresh();
          const portuguese = [document.documentElement.lang, element('begin').textContent,
            element('scene')['aria-label'], element('pairs').textContent, element('ask').textContent];
          element('scene').value = 'interior';
          await element('confirm').onclick();
          state.language = 'en';
          await refresh();
          console.log(JSON.stringify({portuguese, posts: sent(), english: [document.documentElement.lang,
            element('begin').textContent, element('scene').value]}));""")
        self.assertEqual(said["portuguese"][:4], ["pt-BR", "Abrir no headset", "Cena", "43,5 (alvo 45)"])
        self.assertIn("na cena slope", said["portuguese"][4])
        self.assertEqual([(request["scene"], request["quality"]) for request in said["posts"]], [("slope", "detail")])
        self.assertEqual(said["english"], ["en", "Open in the headset", "interior"])

    def test_local_choices_apply_once_and_never_open_anything(self):
        said = self.run_page("""
          await element('mode-none').onclick();
          const initial = [element('scene').value, element('half').checked, sent().length];
          element('begin').onclick();
          const asked = element('ask').textContent;
          const before = sent().length;
          await element('confirm').onclick();
          element('scene').value = 'interior';
          element('half').checked = false;
          state.scenes.push('another');
          await refresh();
          console.log(JSON.stringify({initial, asked, before, sent: sent(),
              later: [element('scene').value, element('half').checked]}));""",
                             defaults={"scene": "slope", "half_rate": True})
        self.assertEqual(said["initial"], ["slope", True, 0])
        self.assertIn("half the headset refresh rate", said["asked"])
        self.assertEqual(said["before"], 0)
        self.assertEqual(said["sent"], [{"scene": "slope", "quality": "balanced", "half_rate": True,
                                         "record": False, "confirm": True}])
        self.assertEqual(said["later"], ["interior", False])

    def test_the_confirmation_sends_exactly_what_it_showed_whatever_is_changed_after_the_click(self):
        said = self.run_page("""
          element('scene').value = 'slope'; element('obs').checked = true;
          element('begin').onclick();
          const asked = element('ask').textContent;
          element('scene').value = 'interior'; element('obs').checked = false;
          await element('confirm').onclick();
          console.log(JSON.stringify({asked, sent: sent()}));""")
        self.assertIn("slope", said["asked"])
        self.assertIn("OBS", said["asked"])
        self.assertIn("default VR graphics settings with ray tracing off", said["asked"])
        self.assertEqual(said["sent"], [{"scene": "slope", "record": True, "picture": 0, "own_frames": True, "confirm": True,
                                         "quality": "detail", "half_rate": False}])

    def test_frame_generation_brings_the_larger_eye_size_and_a_size_picked_after_it_stays(self):
        said = self.run_page("""
          state.ofxr = {available: true, direct: true};
          await refresh();
          const tick = on => { element(on ? 'mode-mod' : 'mode-none').onclick(); return element('quality').value; };
          tick(false);
          const before = element('quality').value, on = tick(true);
          element('begin').onclick();
          const asked = element('ask').textContent;
          await element('confirm').onclick();
          const off = tick(false);
          tick(true); element('quality').value = 'balanced';
          await refresh();
          const picked = element('quality').value;
          tick(false); element('quality').value = 'light';
          const light = [tick(true), tick(false)];
          console.log(JSON.stringify({before, on, asked, off, picked, light, sent: sent()}));""")
        self.assertEqual([said["before"], said["on"], said["off"]], ["balanced", "detail", "balanced"])
        self.assertIn("1792 × 2016", said["asked"])
        self.assertEqual([(request["own_frames"], request["quality"]) for request in said["sent"]], [(True, "detail")])
        self.assertEqual(said["picked"], "balanced")
        self.assertEqual(said["light"], ["light", "light"])

    def test_the_tiles_choose_the_eye_size_and_follow_frame_generation(self):
        said = self.run_page("""
          state.ofxr = {available: true, direct: true};
          await refresh();
          element('mode-none').onclick();
          const lit = () => SIZES.filter(size => element('size-' + size).className === 'tile on');
          const first = lit();
          element('mode-mod').onclick();
          const generating = lit();
          element('size-light').onclick();
          await refresh();
          const picked = [lit(), element('size-light')['aria-pressed'], element('size-detail')['aria-pressed']];
          element('begin').onclick();
          await element('confirm').onclick();
          console.log(JSON.stringify({first, generating, picked, sent: sent()[0].quality, printed: element('printed').open}));""")
        self.assertEqual([said["first"], said["generating"]], [["balanced"], ["detail"]])
        self.assertEqual(said["picked"], [["light"], "true", "false"])
        self.assertEqual(said["sent"], "light")
        self.assertIs(said["printed"], True, "what the open command prints unfolds once it has been started")

    def test_the_numbers_of_a_session_show_only_while_there_is_a_game(self):
        said = self.run_page("""
          const seen = () => [element('meters').hidden, element('boardbar').hidden, element('memorybar').value, element('memorybar').className,
                              element('vr').className];
          await refresh();
          const closed = seen();
          state.game = {running: true, version: '1', faults: 0, why: ''};
          state.vr = {state: 'eyes', pairs_per_second: 30, pair_limit_hz: 30, why: ''};
          state.card = {busy_percent: 80, watts: 200, used_mb: 11900, total_mb: 12282};
          await refresh();
          const full = seen();
          state.card.used_mb = 6141;
          await refresh();
          console.log(JSON.stringify([closed, full, seen()]));""")
        self.assertEqual(said[0], [True, True, 0, "", "big"])
        self.assertEqual((said[1][:2], said[1][3:]), ([False, False], ["tight", "big on"]))
        self.assertEqual(said[2], [False, False, 0.5, "", "big on"])

    def test_the_record_of_the_opening_unfolds_at_its_end_and_goes_on_from_there(self):
        said = self.run_page("""
          const record = element('output');
          state.output = ['one', 'two'];
          await refresh();
          Object.assign(record, {scrollHeight: 900, clientHeight: 260});
          element('printed').open = true;
          element('printed').ontoggle();
          const unfolded = record.scrollTop;
          record.scrollHeight = 950;
          record.scrollTop = 690;
          await refresh();
          const followed = record.scrollTop;
          record.scrollTop = 100;
          await refresh();
          console.log(JSON.stringify([unfolded, followed, record.scrollTop]));""")
        self.assertEqual(said, [900, 950, 100], "it follows the end until the reader scrolls away from it")

    def test_hidden_development_options_take_no_part_in_an_opening(self):
        steps = """
          const first = [element('development').checked, document.body.className, element('scene').value];
          element('scene').value = 'interior';
          element('rehearsal').value = 'play';
          const open = async () => {
            element('begin').onclick();
            const asked = element('ask').textContent;
            await element('confirm').onclick();
            const {scene, rehearsal, flow, tracking, quality} = sent().at(-1);
            return [scene, rehearsal ?? null, flow, tracking, quality, asked.includes('F6'), element('message').textContent];
          };
          const player = await open();
          element('development').checked = true;
          await element('development').onchange();
          element('nav-session').onclick();
          const developer = await open();
          console.log(JSON.stringify({first, player, developer, look: document.body.className,
            kept: calls.filter(call => call.path === '/api/development').map(call => JSON.parse(call.options.body))}));"""
        setup = """state.development = false;
          state.ofxr = {available: true, direct: true};
          state.rehearsal = {run: null, plans: [{id: 'play', ready: true, title: 'Play', scenes: [], items: []}]};"""
        said = self.run_page(steps, defaults={"scene": "slope"}, setup=setup)
        self.assertEqual(said["first"], [False, "", "slope"])
        self.assertEqual(said["player"], ["slope", None, None, None, "detail", False, "Launching. Put on your headset."])
        self.assertEqual(said["developer"], ["interior", "play", None, None, "detail", False, "Launching. Follow progress in the launch log."])
        self.assertEqual((said["look"], said["kept"]), ("dev", [{"on": True}]))

    def test_without_the_technical_header_a_recording_is_still_told_during_a_game(self):
        said = self.run_page("""
          console.log(JSON.stringify([element('ofxrstate').textContent, element('obsstate').textContent]));""",
                             setup="Object.assign(state, {development: false, recording: true, ofxr: {available: true, on: true}, "
                                   "game: {running: true, version: '1', faults: 0, why: ''}});")
        self.assertEqual(said, ["", "Recording requested · Check OBS"])

    def test_the_scale_in_use_stands_beside_the_sizes_and_no_sharpness_anywhere(self):
        settings = json.dumps(fit.listed({"version": 4, "render_scale_percent": 100, "own_render_scale_percent": 75}))
        said = self.run_page("""
          const words = id => element(id).children.map(row => [find(row, node => node.className === 'name')[0].textContent,
                                                               find(row, node => node.className === 'value')[0].textContent]);
          const said = [words('picture')];
          element('groups').children[3].onclick();
          said.push(words('picture'), element('settings').children.map(row => find(row, node => node.className === 'name')[0].textContent));
          for (const name of ['none', 'mod']) {
            await element('mode-' + name).onclick();
            const [input] = find(element('picture').children[0], node => node.tag === 'input');
            said.push(words('picture')[0]);
            input.value = '80';
            await input.onchange();
          }
          console.log(JSON.stringify([said, calls.filter(call => call.path === '/api/fit').map(call => JSON.parse(call.options.body))]));""",
                             setup=f"state.fit = {{locked: false, settings: {settings}}};")
        own = [["Render scale", "75 %"]]
        self.assertEqual(said[0], [own, own, ["Subtitle distance", "Subtitle angle below eye level", "Notices in the corner", "Show FPS in VR", "Language"], ["Render scale", "100 %"], own[0]])
        self.assertEqual(said[1], [{"key": "render_scale_percent", "value": 80}, {"key": "own_render_scale_percent", "value": 80}])

    def test_the_settings_of_the_vr_panel_are_shown_by_group_and_each_change_is_kept_in_order(self):
        settings = json.dumps(fit.listed({"version": 4, "camera_height_cm": 8, "truck_seat_cm": 0, "ui_language": 1}))
        said = self.run_page("""
          const rows = () => element('settings').children.map(row => {
            const [name] = find(row, node => node.className === 'name');
            const [input] = find(row, node => node.tag === 'input' || node.tag === 'select');
            const [value] = find(row, node => node.className === 'value');
            return {name: name.textContent, input, value: value?.textContent};
          });
          const words = () => rows().map(row => [row.name, row.value ?? row.input.value]);
          const input = name => rows().find(row => row.name === name).input;
          const disable = box => { box.checked = false; return box.onchange(); };
          const comfort = words(), before = rows()[1].input;
          state.fit.settings = state.fit.settings.map(one => ({...one}));
          await refresh();
          const same = rows()[1].input === before;
          before.value = '30'; before.oninput();
          const dragged = rows()[1].value;
          await refresh();
          const undisturbed = before.value, answer = fetch;
          let busy = 0, together = 0;
          global.fetch = async (path, options) => {
            if (path !== '/api/fit') return answer(path, options);
            together = Math.max(together, ++busy);
            await new Promise(done => setTimeout(done, 5));
            --busy;
            return answer(path, options);
          };
          const waits = [before.onchange()];
          before.value = '60'; waits.push(before.onchange());
          state.fit.settings[1].value = 60;
          await Promise.all(waits);
          await disable(input('Visor completo no veículo'));
          element('groups').children[1].onclick();
          const hands = words(), ladder = input('Posicionar escada');
          const modes = ladder.children.map(option => [option.value, option.textContent]);
          ladder.value = '2'; await ladder.onchange();
          await disable(input('Relógio vibra'));
          element('groups').children[3].onclick();
          const picture = words();
          state.fit.locked = true; await refresh();
          console.log(JSON.stringify({comfort, same, dragged, undisturbed, hands, modes, picture, together,
            locked: rows().every(row => row.input.disabled), note: element('fitnote').textContent,
            kept: calls.filter(call => call.path === '/api/fit').map(call => JSON.parse(call.options.body))}));""",
                             setup=f"state.fit = {{locked: false, settings: {settings}}}; state.language = 'pt-BR';")
        self.assertEqual(said["comfort"], [["Altura da câmera", "8 cm"], ["Ângulo do giro", "45°"], ["Altura de agachamento", "25 cm"],
                                           ["Giro contínuo", "Giro em passos"], ["Banco do caminhão", "0 cm"], ["Altura na prancha", "0 cm"],
                                           ["Banco da moto", "-9 cm"], ["Quarto em primeira pessoa", "Ligado"], *([["Cenas", "1"]] if fit.SCENES_IN_DEPTH else []),
                                           ["Tutorial", "1"], ["Tamanho das dicas", "1"], ["Inclinação na prancha", "Desligado"],
                                           ["Visor completo no veículo", "Ligado"]])
        self.assertEqual((said["same"], said["dragged"], said["undisturbed"]), (True, "30°", "30"), "a status answer takes nothing out of his hand")
        self.assertEqual(said["hands"], [["Vibração", "100 %"], ["Pulso sempre visível", "Ligado"], ["Só luvas", "Desligado"], ["Duas mãos nas bordas", "Desligado"], ["Cordas e escadas com as mãos", "Ligado"], ["Mostrar o lado que puxa", "Desligado"],
                                         ["Mãos adiantadas", "Desligado"], ["Relógio vibra", "Ligado"], ["Soco no B também", "Desligado"], ["Ombros mais baixos", "0 cm"],
                                         ["Correr com os braços", "20 %"], ["Posicionar escada", "0"]])
        self.assertEqual(said["modes"], [["0", "Imersivo"], ["1", "Estabilizado"], ["2", "Com a cabeça"]])
        self.assertEqual(said["picture"][0], ["Distância das legendas", "1,75 m"])
        self.assertEqual(said["picture"][-1], ["Idioma", "1"])
        self.assertEqual(said["kept"], [{"key": "turn_degrees", "value": 30}, {"key": "turn_degrees", "value": 60},
                                       {"key": "vehicle_visor", "value": 0}, {"key": "ladder_placement", "value": 2}, {"key": "watch_buzz", "value": 0}])
        self.assertEqual(said["together"], 1, "a change waits for the one before it")
        self.assertEqual((said["locked"], said["note"]), (True, "Com o jogo aberto, mude isso no menu de VR."))

    def test_before_an_opening_the_page_says_what_is_missing_or_still_on(self):
        said = self.run_page("""
          const seen = () => [element('ofxrstate').textContent, element('obsstate').textContent];
          state.ofxr = {available: false};
          await refresh();
          const missing = seen();
          state.ofxr = {available: true, direct: true, on: true};
          state.recording = true;
          await refresh();
          const left = seen();
          state.ofxr = {available: true, direct: true};
          state.recording = false;
          await refresh();
          const ready = seen();
          Object.assign(state, {game: {running: true, version: '1', faults: 0, why: ''}, recording: true, ofxr: {available: true, on: true}});
          await refresh();
          console.log(JSON.stringify([missing, left, ready, seen()]));""")
        self.assertEqual(said, [["", ""], ["OFXR: registered", "Recording requested · Check OBS"],
                                ["", ""], ["", ""]], "with a game the state stands in the header")

    def test_advanced_graphics_stays_with_the_confirmed_opening(self):
        said = self.run_page("""
          element('advancedgraphics').checked = true;
          element('begin').onclick();
          const asked = element('ask').textContent;
          element('advancedgraphics').checked = false;
          await element('confirm').onclick();
          console.log(JSON.stringify({asked, sent: sent()}));""")
        self.assertIn("saved quality", said["asked"])
        self.assertIs(said["sent"][0]["advanced_graphics"], True)

    def test_a_second_click_on_open_shows_and_sends_the_new_choice(self):
        said = self.run_page("""
          element('scene').value = 'slope'; element('begin').onclick();
          element('scene').value = 'interior'; element('obs').checked = true; element('begin').onclick();
          const asked = element('ask').textContent;
          await element('confirm').onclick();
          console.log(JSON.stringify({asked, sent: sent()}));""")
        self.assertIn("interior", said["asked"])
        self.assertEqual(said["sent"], [{"scene": "interior", "record": True, "picture": 0, "own_frames": True, "confirm": True,
                                         "quality": "detail", "half_rate": False}])

    def test_completed_checks_are_counted_and_can_be_shown_without_losing_the_live_updates(self):
        said = self.run_page("""
          state.checklist = {title:'Tests',live:false,items:[{text:'Walk',mark:'ok'}, {text:'Jump',mark:'not ok',do:'Raise both arms',see:'He jumps',see_pt_br:'Ele pula'},
                                                           {text:'Track',mark:null}]};
          await refresh();
          const rows = () => element('items').children.map(row => row.children[1].textContent);
          const todo = rows(), tally = element('tally').textContent;
          element('completed').checked = true;
          element('completed').onchange();
          const all = rows();
          const under = element('items').children.map(row => row.children.slice(2).map(line => [line.className, line.textContent]));
          state.checklist.live = true;
          state.checklist.items[1].mark = 'ok';
          await refresh();
          console.log(JSON.stringify({todo,tally,all,under,now:element('tally').textContent}));""")
        self.assertEqual(said["todo"], ["Jump", "Track"])
        self.assertEqual(said["all"], ["Walk", "Jump", "Track"])
        self.assertEqual(said["under"], [[], [["do", "Raise both arms"], ["see", "He jumps"]], []], "what to press and what should happen")
        self.assertIn("1/3", said["tally"])
        self.assertIn("2/3", said["now"])

    def test_a_list_in_two_languages_is_shown_in_the_one_of_the_page(self):
        said = self.run_page("""
          state.checklist = {title:'Tests',title_pt_br:'Testes',live:false,items:[{text:'Walk',text_pt_br:'Ande',mark:null}, {text:'Jump',mark:null}]};
          const seen = [], look = () => seen.push([element('listtitle').textContent, ...element('items').children.map(row => row.children[1].textContent)]);
          for (state.language of ['en', 'pt-BR']) { await refresh(); look(); }
          console.log(JSON.stringify(seen));""")
        self.assertEqual(said, [["Tests", "Walk", "Jump"], ["Testes", "Ande", "Jump"]])

    def test_the_limit_follows_the_confirmation_and_is_never_combined_with_generation(self):
        said = self.run_page("""
          element('mode-none').onclick();
          element('half').checked = true;
          element('begin').onclick();
          const asked = element('ask').textContent;
          element('half').checked = false;
          await element('confirm').onclick();
          element('half').checked = true;
          element('mode-mod').onclick();
          const hidden = element('halfrow').hidden;
          element('begin').onclick();
          await element('confirm').onclick();
          console.log(JSON.stringify({asked, hidden, requests: sent()}));""")
        self.assertIn("half", said["asked"])
        self.assertTrue(said["hidden"])
        self.assertTrue(said["requests"][0]["half_rate"])
        self.assertFalse(said["requests"][1]["half_rate"])

    def test_a_session_that_ran_out_of_card_memory_is_named_beside_the_sizes(self):
        said = self.run_page("""
          const note = () => element('memorynote').textContent, said = [note()];
          state.card_memory = {seconds: 42, least_mb: 380};
          await refresh();
          said.push(note());
          state.language = 'pt-BR';
          await refresh();
          said.push(note());
          state.card_memory = null;
          await refresh();
          console.log(JSON.stringify([...said, note(), element('quality').value, sent().length]));""")
        self.assertEqual([said[0], said[3], said[4], said[5]], ["", "", "detail", 0], "it says nothing without a cause and changes nothing")
        self.assertIn("for 42 s", said[1])
        self.assertIn("por 42 s", said[2])

    def test_pair_target_is_reported_by_the_session_only_while_active(self):
        said = self.run_page("""
          const pairs = () => element('pairs').textContent;
          state.vr = {state:'eyes', pairs_per_second:43.52, pair_limit_hz:45};
          await refresh();
          const paced = pairs();
          state.vr.pair_limit_hz = 0;
          element('half').checked = true;
          await refresh();
          const free = pairs();
          delete state.vr.pair_limit_hz;
          await refresh();
          console.log(JSON.stringify([paced,free,pairs()]));""")
        self.assertEqual(said, ["43.5 (target 45)", "43.5", "43.5"])

    def test_rehearsal_preview_posts_only_on_an_explicit_load_in_the_active_run(self):
        said = self.run_page("""
          state.language = 'pt-BR';
          state.rehearsal = {plans: [
            {id:'construction', revision:1, ready:false, title:'CQP', scenes:[], items:[]},
            {id:'wrist', revision:1, ready:true, title:'Pulso', scenes:['slope'], items:[{text:'Confira a carga.'}]}
          ]};
          await refresh();
          element('rehearsal').value = 'wrist';
          element('rehearsal').onchange();
          const before = element('loadrehearsal').disabled;
          const steps = element('rehearsalsteps').children.map(row => row.textContent);
          state.rehearsal.run = '20261221-040501';
          await refresh();
          const active = element('loadrehearsal').disabled;
          await element('loadrehearsal').onclick();
          element('rehearsal').value = 'construction';
          element('rehearsal').onchange();
          await element('loadrehearsal').onclick();
          console.log(JSON.stringify({before, active, steps, pending:element('loadrehearsal').disabled,
            posts:calls.filter(call => call.path === '/api/rehearsal').map(call => JSON.parse(call.options.body))}));""")
        self.assertEqual(said, {"before": True, "active": False, "pending": True, "steps": ["Confira a carga."],
                                "posts": [{"id": "wrist", "language": "pt-BR", "run": "20261221-040501"}]})

    def test_preselected_rehearsal_is_part_of_the_headset_open_confirmation(self):
        said = self.run_page("""
          state.rehearsal = {plans: [
            {id:'wrist', title:'Wrist', ready:true, items:[], scenes:[]},
            {id:'clarity', title:'Clarity', ready:true, items:[], scenes:[]}
          ]};
          await refresh();
          element('rehearsal').value = 'wrist';
          element('begin').onclick();
          const before = sent().length, confirmation = element('ask').textContent;
          element('rehearsal').value = 'clarity';
          await element('confirm').onclick();
          console.log(JSON.stringify({before, confirmation, request:sent()[0]}));""")
        self.assertEqual(said["before"], 0)
        self.assertIn("Start with Wrist in VR.", said["confirmation"])
        self.assertEqual(said["request"]["rehearsal"], "wrist")

    def test_image_labels_show_separate_values_and_expire_without_another_poll(self):
        said = self.run_page("""
          state.language = 'pt-BR';
          state.image = {age_ms:100, expires_ms:3000, delivery:'reused', render_scale_percent:70, eye_percent:100,
            dlss_input_left:1072, dlss_input_right:1064, dlss_input_height:1208,
            eye_copy:{source_width:1536, source_height:1728, width:1792, height:2016,
                      transfer:'srgb_shader', pixel_matched:false, detail_percent:0}};
          await refresh();
          const shown = ['renderscale','detailfilter','dlssinput','dlssoutput','eyecopy','pixelmatch','imageage','measured']
            .map(id => element(id).textContent);
          expireImage(performance.now() + 4000);
          console.log(JSON.stringify({shown, expired:element('renderscale').textContent, hidden:element('measured').hidden}));""")
        self.assertEqual(said["shown"][:6],
                         ["70%", "0%", "E 1072 × 1208 · D 1064 × 1208", "—", "1536 × 1728 → 1792 × 2016", "Não"])
        self.assertIn("Imagem reutilizada", said["shown"][6])
        self.assertEqual(said["shown"][7], "Escala em uso · 100% · Medição no jogo · E 1072 × 1208 · D 1064 × 1208")
        self.assertTrue(said["hidden"])
        self.assertEqual(said["expired"], "—")

    def test_only_current_evidence_goes_with_a_render_size(self):
        said = self.run_page("""
          const image = {age_ms:100, expires_ms:3000, delivery:'fresh', render_scale_percent:80};
          const read = extra => {
            showImage({...image, ...extra});
            return [element('renderscale').textContent, element('measured').textContent, element('measured').hidden];
          };
          console.log(JSON.stringify([read({eye_percent:100}), read({}),
            read({dlss_input_left:1520, dlss_input_right:1512, dlss_input_height:1712})]));""")
        self.assertEqual(said, [["80%", "Active scale · 100%", False], ["80%", "", True],
                                ["80%", "Measured in game · L 1520 × 1712 · R 1512 × 1712", False]])

    def test_external_registration_warns_only_for_native_generation_and_never_changes_the_selection(self):
        said = self.run_page("""
          state.ofxr = {on:true, loaded:true, generating:true, multiplier:3, headset_fps:89.6};
          await refresh();
          const before = [mode(), element('conflict').hidden, element('frames').textContent];
          await element('mode-none').onclick();
          const after = [mode(), element('conflict').hidden];
          element('begin').onclick();
          await element('confirm').onclick();
          console.log(JSON.stringify([before, after, sent()[0]]));""")
        self.assertEqual(said[:2], [["mod", False, "registered, loaded, generating, 3x, 90 in the headset"], ["none", True]])
        self.assertFalse({"ofxr", "flow", "tracking", "own_frames"} & said[2].keys())

    def test_direct_turn_controls_select_speed_or_snap_and_their_current_state_in_both_languages(self):
        settings = json.dumps(fit.listed({"version": 4, "smooth_turn_dps": 0}))
        said = self.run_page("""
          const label = () => element('turn-now').textContent;
          const before = label();
          const speed = state.fit.settings.find(item => item.key === 'smooth_turn_dps');
          speed.value = 90;
          await element('turn-smooth').onclick();
          const smooth = label();
          state.language = 'pt-BR';
          await refresh();
          const pt = label();
          speed.value = 0;
          await element('turn-snap').onclick();
          const snap = label();
          console.log(JSON.stringify([before, smooth, pt, snap, calls.filter(call => call.path === '/api/fit')
            .map(call => JSON.parse(call.options.body))]));""", setup=f"state.fit = {{locked:false, settings:{settings}}};")
        self.assertIn("Snap turn", said[0])
        self.assertIn("Smooth turn", said[1])
        self.assertIn("90°/s", said[1])
        self.assertIn("Giro contínuo", said[2])
        self.assertIn("Giro em passos", said[3])
        self.assertEqual(said[4], [{"key": "smooth_turn_dps", "value": 90}, {"key": "smooth_turn_dps", "value": 0}])

    def test_quick_scale_choices_follow_the_mode_and_cannot_write_while_playing(self):
        settings = json.dumps(fit.listed({"version": 4, "render_scale_percent": 85}))
        said = self.run_page("""
          const initial = [element('drawnpixels').textContent, element('configured').textContent];
          for (const value of [50, 60, 70, 80, 85, 90, 95, 100]) await element('scale-' + value).onclick();
          await element('mode-none').onclick();
          await element('scale-90').onclick();
          state.fit.locked = true;
          await refresh();
          console.log(JSON.stringify([initial, element('scale-100').disabled, calls.filter(call => call.path === '/api/fit')
            .map(call => JSON.parse(call.options.body))]));""", setup=f"state.fit = {{locked:false, settings:{settings}}};")
        self.assertEqual(said[0][0], "1432 × 1616")
        self.assertIn("Balanced", said[0][1])
        self.assertIn("80 %", said[0][1])
        self.assertTrue(said[1])
        self.assertEqual(said[2], [{"key": "own_render_scale_percent", "value": value} for value in (50, 60, 70, 80, 85, 90, 95, 100)]
                         + [{"key": "render_scale_percent", "value": 90}])

    def test_the_multiplier_is_not_proof_that_the_layer_is_generating(self):
        self.assertEqual(self.run_page("""
          const base = {available:true, on:true, multiplier:3};
          console.log(JSON.stringify([base, {...base, loaded:false}, {...base, loaded:true},
            {...base, loaded:true, paused:true}, {...base, loaded:true, generating:false}].map(frames)));"""),
            ["registered", "registered, not loaded", "registered, loaded, no telemetry",
             "registered, loaded, paused", "registered, loaded, not generating"])


if __name__ == "__main__":
    unittest.main()
