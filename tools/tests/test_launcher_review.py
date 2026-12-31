"""Marks, review times and the active VR profile on the development page."""
import sys
import unittest
from html.parser import HTMLParser
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
import test_launcher_page
import test_launcher


class Sections(unittest.TestCase):
    def test_each_section_keeps_its_options_and_the_start_and_language_are_always_reachable(self):
        class Sections(HTMLParser):
            def __init__(self):
                super().__init__()
                self.open, self.parts, self.buttons = [None], {}, {}

            def handle_starttag(self, tag, attrs):
                attrs = dict(attrs)
                name = attrs.get("id", "")
                parent = name if name.startswith("view-") else self.open[-1]
                if name:
                    self.parts[name] = parent
                if name.startswith("nav-"):
                    self.buttons[name[4:]] = attrs.get("aria-controls")
                if tag not in test_launcher_page.Parts.VOID:
                    self.open.append(parent)

            def handle_endtag(self, tag):
                if tag not in test_launcher_page.Parts.VOID:
                    self.open.pop()

        page = Sections()
        page.feed(test_launcher_page.web.PAGE.read_text(encoding="utf-8"))
        tabs = {
            "image": "mode-mod mode-none size-light size-balanced size-detail size-standard picture memorynote",
            "tests": "review reviewsteps reviewselect seeimage seeobs",
            "comfort": "groups settings",
            "session": "obs half advancedgraphics development scene rehearsal loadrehearsal completed technical printed",
        }
        self.assertEqual(page.buttons, {k: "view-" + k for k in tabs})
        for key, parts in tabs.items():
            for part in parts.split():
                self.assertEqual(page.parts[part], "view-" + key, part)
        for part in "begin close confirm cancel quicklanguage conflict".split():
            self.assertIsNone(page.parts[part], part)
        self.assertLessEqual({"obsstate", "ofxrstate", "notice"}, page.parts.keys())


class DesktopMarks(test_launcher.Served):
    def test_r48_combines_stereo_immersion_and_continuity_without_inheriting_marks(self):
        reviews = test_launcher.app.rehearsals
        plans = reviews.catalog()
        original = dict(plan="review-r47", revision=1, item="vr-readings", previous=None, mark="ok")
        self.assertTrue(self.call("POST", "/api/review", original)[1]["ok"])
        previous = reviews.kept_path(self.lab, plans["review-r47"])
        kept = previous.read_bytes()
        plan = plans["review-r48"]
        self.assertTrue(plan["ready"])
        self.assertEqual(reviews.REVIEWS[0], plan["id"])
        for language in reviews.LANGUAGES:
            steps = plan[language]["items"]
            self.assertEqual(len(steps), 28)
            self.assertEqual([step["id"] for step in steps[:2]], ["stereo", "assisted-baseline"])
            self.assertEqual([step["id"] for step in steps[13:16]], ["room-return", "scene-read", "scene-choice"])
            self.assertTrue(all(step["mark"] is None and ". " in step["text"] for step in steps))
        change = dict(original, plan="review-r48", item="stereo", mark="not ok")
        self.assertTrue(self.call("POST", "/api/review", change)[1]["ok"])
        sheet = test_launcher.app.run_files.load(reviews.kept_path(self.lab, plan))
        self.assertEqual(sheet["items"][0]["mark"], "not ok")
        self.assertIn("dois olhos", sheet["items"][0]["text_pt_br"])
        self.assertEqual(previous.read_bytes(), kept)

    def test_r47_has_its_own_bilingual_steps_marks_and_opening_times(self):
        reviews = test_launcher.app.rehearsals
        older = {}
        for plan, item in (("review-r45", "jump-foot"), ("review-r46", "board-motion")):
            data = dict(plan=plan, revision=1, item=item, previous=None, mark="ok")
            self.assertTrue(self.call("POST", "/api/review", data)[1]["ok"])
            path = reviews.kept_path(self.lab, reviews.catalog()[plan])
            older[path] = path.read_bytes()
        plans = {row["id"]: row for row in self.state()["rehearsal"]["plans"]}
        current = plans["review-r47"]
        self.assertEqual([item["id"] for item in current["items"]], ["vr-readings", "scale-motion", "desktop-cancel"])
        self.assertTrue(all(item["mark"] is None for item in current["items"]))
        verdict = dict(plan=current["id"], revision=1, item="vr-readings", previous=None, mark="ok")
        self.assertTrue(self.call("POST", "/api/review", verdict)[1]["ok"])
        self.assertFalse(self.call("POST", "/api/review", dict(verdict, item="board-motion"))[1]["ok"])
        self.assertEqual({path: path.read_bytes() for path in older}, older)
        self.assertFalse((self.lab / "checklist.json").exists())
        path = reviews.kept_path(self.lab, current)
        sheet = test_launcher.app.run_files.load(path)
        for item in sheet["items"]:
            for key in ("text", "do", "see"):
                en, pt = item[key], item[key + "_pt_br"]
                self.assertTrue(en and pt and en != pt)
                self.assertLessEqual(max(len(en.encode()), len(pt.encode())), 200)
        self.assertIn("OpenXR", sheet["items"][0]["text_pt_br"])
        self.assertIn("Cancelar", sheet["items"][2]["do_pt_br"])
        selection = dict(id=current["id"], revision=1)
        event = dict(id="vr-readings", mark="ok", at="21:04:07")
        reply = dict(rehearsal=dict(selection, opening_marks=[event]))
        self.assertEqual(reviews.reviewed(sheet, selection, reply)["items"][0]["marked_at"], event["at"])
        self.assertNotIn("review_revision", reviews.reviewed(sheet, dict(selection, id="review-r46"), reply))
        self.nothing_ran()

    def test_a_utf8_signature_on_a_saved_review_keeps_the_catalog_and_mark_visible(self):
        data = {"plan": "review-r46", "revision": 1, "item": "board-motion", "previous": None, "mark": "ok"}
        self.assertTrue(self.call("POST", "/api/review", data)[1]["ok"])
        path = self.lab / "launcher-rehearsals/review-r46/1/checklist.json"
        saved = b"\xef\xbb\xbf" + path.read_bytes()
        path.write_bytes(saved)
        rehearsal = self.state()["rehearsal"]
        self.assertIn("plans", rehearsal)
        review = next(plan for plan in rehearsal["plans"] if plan["id"] == "review-r46")
        self.assertEqual(review["items"][0]["mark"], "ok")
        self.assertEqual(path.read_bytes(), saved)
        self.nothing_ran()

    def test_new_review_marks_do_not_change_the_older_review_or_the_personal_list(self):
        data = {"plan": "review-r46", "revision": 1, "item": "board-motion", "previous": None, "mark": "ok"}
        plans = lambda: {row["id"]: row for row in self.state()["rehearsal"]["plans"]}
        before = plans()
        self.assertIn("review-r46", before)
        ids = [item["id"] for item in before["review-r46"]["items"]]
        self.assertEqual(ids, ["board-motion", "cab-motion", "compass", "terminal-stick", "vr-panel", "terminal-light"])
        self.assertTrue(self.call("POST", "/api/review", data)[1]["ok"])
        self.assertFalse(self.call("POST", "/api/review", {**data, "plan": "play"})[1]["ok"])
        self.assertFalse(self.call("POST", "/api/review", {**data, "plan": "review-r45"})[1]["ok"])
        self.assertFalse(self.call("POST", "/api/review", {**data, "revision": 2})[1]["ok"])
        self.assertFalse(self.call("POST", "/api/review", {**data, "plan": ["not a review"]})[1]["ok"])
        after = plans()
        self.assertEqual(before["review-r45"], after["review-r45"])
        self.assertEqual(after["review-r46"]["items"][0]["mark"], "ok")
        self.assertFalse((self.lab / "checklist.json").exists())
        self.nothing_ran()

    def test_a_mark_updates_only_the_shown_review_and_never_an_active_or_newer_verdict(self):
        original = self.lab / "checklist.json"
        original.write_text('{"title":"My list","items":[{"id":"jump-foot","text":"Jump","mark":"ok"}]}')
        path = "/api/review"
        request = dict(revision=1, item="jump-foot", previous=None, mark="not ok")
        self.assertEqual(self.call("POST", path, request, token=None)[0], 403)
        self.assertEqual(self.call("GET", path)[0], 405)
        def save(**changes):
            return self.call("POST", path, {**request, **changes})[1]["ok"]
        def first():
            plans = self.state()["rehearsal"]["plans"]
            return next(p for p in plans if p["id"] == "review-r45")["items"][0]["mark"]
        self.assertTrue(save())
        self.assertEqual(first(), "not ok")
        self.assertFalse(save(mark="ok"))
        for bad in (dict(revision=True), dict(revision=2), dict(item="../"), dict(mark="pass")):
            self.assertFalse(save(previous="not ok", **bad))
        self.assertFalse(self.call("POST", path, {"item":"jump-foot","revision":1,"previous":"not ok"})[1]["ok"])
        for name in ("active.json", "session.json", "window.json"):
            busy = self.lab / name
            busy.write_text("{}")
            self.assertFalse(save(previous="not ok", mark="ok"))
            busy.unlink()
        self.assertEqual(first(), "not ok")
        self.assertTrue(save(previous="not ok", mark="ok"))
        self.assertEqual(first(), "ok")
        self.assertTrue(save(previous="ok", mark=None))
        self.assertIsNone(first())
        self.assertIn('"mark":"ok"', original.read_text())
        self.nothing_ran()


@unittest.skipUnless(test_launcher_page.NODE, "the script of the page is run with node")
class Review(unittest.TestCase):
    run_page = test_launcher_page.Script.run_page

    shortcut = """
        global.location = {hash:'#tests'};
        state.development = false;
        state.language = 'en';
        const sheet = {id:'review-r46',revision:1,ready:true,title:'R46',scenes:[],
                       items:[{id:'board-motion',text:'Board',mark:null},{id:'cab-motion',text:'Cab',mark:null}]};
        const catalog = {run:null,editable:true,plans:[sheet,{...sheet,id:'play',title:'Play'}]};
        state.rehearsal = catalog;
    """

    def test_r48_starts_with_stereo_and_keeps_full_instructions_under_the_first_sentence(self):
        result = self.run_page("""
          const select = element('rehearsal'), first = element('reviewsteps').children[0].children[0];
          const title = first.children[0].children.at(-1).textContent;
          const before = [select.value,element('reviewcount').textContent,title,first.children[1]?.textContent];
          select.value = 'review-r47';
          select.onchange();
          console.log(JSON.stringify([before,element('listtitle').textContent,sent().length]));""", setup="""
            global.location = {hash:'#tests'};
            state.development = false;
            state.language = 'pt-BR';
            const plan = (id,title,text) => ({id,revision:1,ready:true,title,scenes:[],
              items:[{id:'stereo',text,mark:null}]});
            state.rehearsal = {run:null,editable:true,plans:[
              plan('review-r47','R47','R47'),plan('review-r48','R48','Olhe à frente. Confira a profundidade.')]};
        """)
        self.assertEqual(result, [["review-r48", "0/1", "1. Olhe à frente.", "Confira a profundidade."], "R47", 0])

    def test_r47_opens_first_cancel_leaves_navigation_live_and_older_lists_remain_available(self):
        result = self.run_page("""
          const select = element('rehearsal'), before = [select.value,element('reviewcount').textContent];
          const icons = element('reviewsteps').children.map(row => row.children[0].children[0].children[0].children[0].href);
          element('begin').onclick();
          const proposed = element('ask').textContent;
          element('cancel').onclick();
          element('nav-image').onclick();
          const image = !element('view-image').hidden;
          element('nav-tests').onclick();
          const after = [element('sure').hidden,image,!element('view-tests').hidden,select.value,
                         element('reviewselect').disabled,sent().length];
          const titles = ['review-r46','review-r45'].map(id => {
            select.value = id;
            select.onchange();
            return element('listtitle').textContent;
          });
          console.log(JSON.stringify([before,icons,proposed,after,titles]));""", setup="""
            global.location = {hash:'#tests'};
            state.development = false;
            state.language = 'pt-BR';
            const review = (id,title,ids) => ({id,revision:1,ready:true,title,scenes:[],
              items:ids.map(id => ({id,text:id,mark:null}))});
            state.rehearsal = {run:null,editable:true,plans:[
              review('review-r45','R45',['jump-foot']),review('review-r46','R46',['board-motion']),
              review('review-r47','R47 · Visor e imagem',['vr-readings','scale-motion','desktop-cancel'])]};
        """)
        self.assertEqual(result[0], ["review-r47", "0/3"])
        self.assertEqual(result[1], ["#i-rate", "#i-eye", "#i-discard"])
        self.assertIn("R47 · Visor e imagem", result[2])
        self.assertEqual(result[3], [True, True, True, "review-r47", False, 0])
        self.assertEqual(result[4], ["R46", "R45"])

    def test_a_missing_poll_keeps_the_rehearsal_and_an_explicit_default(self):
        results = self.run_page("""
          const select = element('rehearsal'), answers = [], original = global.fetch;
          global.fetch = async () => { throw Error('offline'); };
          await refresh();
          global.fetch = original;
          await refresh();
          element('begin').onclick();
          await element('confirm').onclick();
          answers.push(sent()[0].rehearsal);
          for (const choice of ['play', '']) {
            select.value = choice;
            select.onchange();
            state.rehearsal = {why:'The rehearsal files could not be read.'};
            await refresh();
            await refresh();
            state.rehearsal = catalog;
            await refresh();
            answers.push(select.value);
          }
          console.log(JSON.stringify(answers));""", setup=self.shortcut)
        self.assertEqual(results, ["review-r46", "play", ""])

    def test_a_failed_rehearsal_preview_only_blocks_a_launch_with_a_selected_plan(self):
        results = self.run_page("""
          const unavailable = {why:'The rehearsal files could not be read.'};
          const disabled = async status => {
            state.rehearsal = status;
            await refresh();
            return element('begin').disabled;
          };
          const selected = await disabled(unavailable);
          await disabled(catalog);
          element('reviewselect').onclick();
          const ordinary = await disabled(unavailable);
          state.busy = 'busy';
          const occupied = await disabled(unavailable);
          state.busy = '';
          await disabled(catalog);
          global.fetch = async () => { throw Error('offline'); };
          await refresh();
          console.log(JSON.stringify([selected, ordinary, occupied, element('begin').disabled]));
        """, setup=self.shortcut)
        self.assertEqual(results, [True, False, True, True])

    def test_two_different_steps_can_be_marked_while_the_first_save_is_waiting(self):
        results = self.run_page("""
          const original = global.fetch;
          let release;
          const waiting = new Promise(resolve => release = resolve);
          global.fetch = async (url, options) => {
            if (url === '/api/review') {
              const data = JSON.parse(options.body);
              if (data.item === 'board-motion') await waiting;
              sheet.items.find(item => item.id === data.item).mark = data.mark;
            }
            return original(url, options);
          };
          const steps = element('reviewsteps').children;
          const first = steps[0].children[1].children[0].onclick();
          const second = steps[1].children[1].children[1].onclick();
          release();
          await Promise.all([first, second]);
          console.log(JSON.stringify([sheet.items.map(item=>item.mark), element('reviewcount').textContent]));
        """, setup=self.shortcut)
        self.assertEqual(results, [["ok", "not ok"], "2/2"])

    def test_saved_and_loaded_messages_follow_language_changes(self):
        results = self.run_page("""
          const notes = () => [element('reviewnote').textContent, element('rehearsalmessage').textContent];
          await element('reviewsteps').children[0].children[1].children[0].onclick();
          state.language = 'pt-BR';
          catalog.run = 'A';
          await refresh();
          const saved = notes();
          await element('loadrehearsal').onclick();
          state.language = 'en';
          await refresh();
          console.log(JSON.stringify([saved, notes()]));""", setup=self.shortcut)
        self.assertEqual(results, [["Marca salva.", ""], ["Rehearsal loaded.", "Rehearsal loaded."]])

    def test_every_performance_step_has_a_distinct_picture_and_a_single_preview(self):
        names = self.run_page("""
          const items=['board-motion','cab-motion','compass','terminal-stick','vr-panel','terminal-light'].map(id =>
            ({id,text:id,mark:null}));
          state.rehearsal = {run:null,editable:true,plans:[{id:'review-r46',revision:1,ready:true,
            title:'Performance',scenes:[],items}]};
          await refresh();
          const icons = element('reviewsteps').children.map(row => {
            const summary = row.children[0].children[0];
            return [summary.children[0]?.children[0]?.href,summary.children[1]?.textContent];
          });
          const before = [element('rehearsalsteps').hidden,element('items').children.length];
          state.rehearsal.run = 'A';
          await refresh();
          console.log(JSON.stringify([icons,before,element('rehearsalsteps').hidden]));""")
        icons, before, hidden = names
        self.assertEqual([name for name, title in icons],
                         ['#i-board', '#i-cab', '#i-compass', '#i-map', '#i-panel', '#i-beam'])
        self.assertTrue(all(title for _, title in icons))
        self.assertEqual(before, [True, 6])
        self.assertFalse(hidden)

    def test_session_matches_the_confirmed_review_then_restores_the_default_list(self):
        values = self.run_page("""
          const plan = {id:'review-r46',revision:1,ready:true,title:'R46 · Performance',scenes:[],
                        items:[{text:'Shadow',mark:null},{text:'Compass',mark:'ok'}]};
          state.rehearsal = {run:null,editable:true,plans:[plan]};
          const seen = [], note = () => seen.push([element('listtitle').textContent,element('listnote').textContent,
            ...element('items').children.map(row => row.children[1].textContent)]);
          await refresh();
          note();
          state.checklist = {title:'Own',items:[{text:'Original',mark:null}]};
          await refresh();
          element('begin').onclick();
          element('rehearsal').value = '';
          element('rehearsal').onchange();
          note();
          element('cancel').onclick();
          note();
          state.language = 'pt-BR';
          element('rehearsal').value = plan.id;
          await refresh();
          note();
          state.rehearsal.run = 'A';
          state.checklist.live = true;
          await refresh();
          note();
          console.log(JSON.stringify(seen));""")
        for i in (0, 1, 3):
            self.assertEqual(values[i][0], 'R46 · Performance')
            self.assertIn('roteiro' if i == 3 else 'rehearsal', values[i][1].lower())
            self.assertEqual(values[i][2:], ['Shadow'])
        for i in (2, 4):
            self.assertEqual(values[i][0], 'Own')
            self.assertEqual(values[i][2:], ['Original'])

    def test_only_the_current_review_points_to_tests(self):
        notes = self.run_page("""
          const plan = {id:'review-r46',revision:1,ready:true,title:'Performance',scenes:[],
                        items:[{id:'new',text:'Heading',mark:null}]};
          const previous = {...plan,id:'review-r45',title:'Previous'};
          const play = {...plan,id:'play',title:'Play'};
          state.rehearsal = {run:null,editable:true,plans:[previous,plan,play]};
          await refresh();
          const hint = () => element('listnote').textContent;
          const pick = id => {
            element('rehearsal').value = id;
            element('rehearsal').onchange();
            return [element('listtitle').textContent,hint()];
          };
          const notes = [pick(plan.id),pick(play.id),pick(previous.id)];
          state.rehearsal.plans = [previous,play];
          await refresh();
          notes.push([element('listtitle').textContent,hint()]);
          console.log(JSON.stringify(notes));""")
        self.assertEqual([v[0] for v in notes], ["Performance", "Play", "Previous", "Previous"])
        self.assertEqual(["Tests" in v[1] for v in notes], [True, False, False, True])
        self.assertTrue(all("VR" in v[1] for v in notes))

    def test_current_review_and_navigation_preserve_pending_choices(self):
        result = self.run_page("""
          const current = {id:'review-r46', revision:1,ready:true,title:'Performance',scenes:[],
            items:[{id:'board-motion',text:'Board',do:'Ride',see:'Shadow',mark:null}]};
          state.rehearsal = {run:null,editable:true,plans:[
            {...current,id:'review-r45',title:'Previous'},current]};
          await refresh();
          const selected = element('rehearsal').value;
          element('nav-image').onclick();
          const picture = [element('view-image').hidden,element('view-tests').hidden];
          element('nav-session').onclick();
          element('nav-tests').onclick();
          await refresh();
          const listing = [element('rehearsal').value,element('view-tests').hidden,element('view-session').hidden];
          await element('reviewsteps').children[0].children[1].children[0].onclick();
          const marks = calls.filter(c=>c.path==='/api/review').map(c=>JSON.parse(c.options.body));
          console.log(JSON.stringify([selected,picture,listing,marks,sent().length]));""")
        self.assertEqual(result, ["review-r46", [False, True], ["review-r46", False, True],
                                  [dict(plan="review-r46", revision=1, item="board-motion", previous=None, mark="ok")], 0])

    def test_compact_verdicts_are_labelled_in_both_languages_even_when_disabled(self):
        result = self.run_page("""
          const plan = {id:'review-r46', revision:1, ready:true, title:'Performance', scenes:[],
                        items:[{id:'board-motion',text:'Board',mark:'ok'}]};
          state.rehearsal = {run:null,editable:true,plans:[plan]};
          const check = async () => {
            await refresh();
            const [row] = element('reviewsteps').children;
            return [element('reviewstats').textContent, ...row.children[1].children.map(button =>
              [button['aria-label'],button.title,button['aria-pressed'],button.disabled])];
          };
          const first = await check();
          state.language='pt-BR';
          state.rehearsal.editable=false;
          console.log(JSON.stringify([first,await check()]));""")
        for index, labels in enumerate([("Passed","Failed","Not tested"), ("Aprovado","Reprovado","Não testado")]):
            self.assertEqual(result[index][1:], [[word,word,str(n == 0).lower(),bool(index)] for n,word in enumerate(labels)])
        self.assertNotIn("1 aprovados", result[1][0])

    def test_language_is_reachable_in_the_header_and_uses_the_existing_vr_setting(self):
        result = self.run_page("""
          const picker = element('quicklanguage');
          const before = [picker.value,picker.disabled,calls.filter(c=>c.path==='/api/fit').length];
          picker.value = '1';
          state.language = 'pt-BR';
          await picker.onchange();
          state.fit.locked = true;
          await refresh();
          console.log(JSON.stringify([before,picker.value,picker.disabled,document.documentElement.lang,
            calls.filter(c=>c.path==='/api/fit').map(c=>JSON.parse(c.options.body))]));""",
            setup="state.language='en';state.fit={locked:false,settings:[]};")
        self.assertEqual(result, [["0", False, 0], "1", True, "pt-BR", [{"key":"ui_language","value":1}]])

    def test_standard_dev_shortcut_shows_the_steps_and_queues_the_review_without_opening(self):
        result = self.run_page("""
          const plan = {id:'review-r45',revision:1,ready:true,title:'R45',scenes:[],
            items:[{id:'jump-foot',text:'Pulo',do:'Corra',see:'Sem pausa',mark:null}]};
          state.language = 'pt-BR';
          state.rehearsal = {run:null,plans:[plan]};
          await refresh();
          const first = [element('rehearsal').value,element('review').hidden,element('reviewcount').textContent,
                         element('reviewsteps').children.length,sent().length];
          element('begin').onclick();
          const prompt = element('ask').textContent;
          await element('confirm').onclick();
          element('reviewselect').onclick();
          await refresh();
          console.log(JSON.stringify([first,prompt,sent()[0].rehearsal,element('rehearsal').value]));""")
        self.assertEqual(result[0], ["review-r45", False, "0/1", 1, 0])
        self.assertIn("R45", result[1])
        self.assertEqual(result[2:], ["review-r45", ""])

    def test_review_times_stay_visible_only_while_the_current_panel_reports_them(self):
        said = self.run_page("""
          const items = [{text:'Walk',mark:'ok'},{text:'Jump',mark:'ok',marked_at:'20:01:02'},
                         {text:'Leaves',mark:'not ok',marked_at:'20:01:55'}];
          state.checklist = {live:true,title:'Test',items,review_revision:3};
          const showTimes = async () => {
            await refresh();
            return [element('listnote').textContent,...element('items').children.map(row=>row.children[1].textContent)];
          };
          const current = await showTimes();
          state.language = 'pt-BR';
          element('completed').checked = true;
          const all = await showTimes();
          state.checklist = {live:true,title:'Test',items:items.map(({text,mark})=>({text,mark}))};
          console.log(JSON.stringify({current,all,reopened:await showTimes(),sent:sent()}));""")
        self.assertIn("Revision 3", said["current"][0])
        self.assertIn("2/3", said["current"][0])
        self.assertEqual(len(said["current"]), 3)
        self.assertIn("Jump", said["current"][1])
        self.assertIn("20:01:02", said["current"][1])
        self.assertIn("20:01:55", said["current"][2])
        self.assertIn("Guardado", said["all"][1])
        self.assertIn("Nesta sessão", said["all"][2])
        self.assertEqual(said["reopened"][1:], ["Walk", "Jump", "Leaves"])
        self.assertEqual(said["sent"], [])

    def test_saved_marks_are_never_reported_as_passes_in_this_opening(self):
        said = self.run_page("""
          state.checklist = {title:'Tests', live:false, items:[{text:'Jump',mark:'ok'}]};
          const notes = [];
          for (const language of ['en','pt-BR']) {
            state.language = language;
            for (const current of [false,true]) {
              state.checklist.live = current;
              await refresh();
              notes.push([element('tally').textContent,element('listnote').textContent,element('items').children.length]);
            }
          }
          console.log(JSON.stringify({notes, sent: sent()}));""")
        self.assertEqual(said["sent"], [])
        for index, (total, note, count) in enumerate(said["notes"]):
            self.assertIn("1/1", total)
            self.assertIn("Saved results" if index < 2 else "Resultados salvos", total)
            self.assertIn("sessions" if index < 2 else "sessões", note)
            self.assertEqual(count, 0)

    def test_one_measured_view_is_separate_from_the_next_opening_and_never_mirrored(self):
        said = self.run_page("""
          state.image = {age_ms:100,expires_ms:3000,delivery:'fresh',eye_percent:80,
              single_input:{width:1432,height:1616},
              review:{profile:'Performance, no enlargement',active:true,views:1,scale:80,hz:90}};
          const read = () => ['measured','dlssinput','dlssoutput','reviewprofile'].map(id=>element(id).textContent);
          await refresh();
          const english = read();
          state.language = 'pt-BR';
          await refresh();
          const portuguese = read();
          expireImage(performance.now() + 4000);
          console.log(JSON.stringify([english,portuguese,read(),sent()]));""")
        self.assertEqual(said[0][:3], ["Active scale · 80% · Measured in game · 1 view · 1432 × 1616", "1 view · 1432 × 1616", "—"])
        self.assertEqual(said[1][:3], ["Escala em uso · 80% · Medição no jogo · 1 vista · 1432 × 1616", "1 vista · 1432 × 1616", "—"])
        self.assertIn("Performance, no enlargement", said[0][3])
        self.assertIn("Performance sem ampliação", said[1][3])
        self.assertEqual(said[2:], [["", "—", "—", ""], []])

    def test_current_profile_is_separate_from_marks_and_expires_with_the_stereo_sample(self):
        said = self.run_page("""
          state.language = 'pt-BR';
          state.checklist = {live:true,title:'Tests',items:[{text:'120 Hz',mark:null}]};
          state.image = {age_ms:100,expires_ms:3000,delivery:'fresh',
              review:{profile:'Performance',active:true,views:1,scale:85,hz:120}};
          const line = () => element('reviewprofile').textContent;
          await refresh();
          const active = line();
          state.image.review.active = false;
          state.image.review.views = 2;
          await refresh();
          const changed = line();
          state.language = 'en';
          await refresh();
          const english = line();
          expireImage(performance.now() + 4000);
          console.log(JSON.stringify({active,changed,english,expired:line(),remaining:element('items').children.length,
              submitted:sent(),mark:state.checklist.items[0].mark}));""")
        for word in ("Performance", "1 vista", "85%", "120 Hz"):
            self.assertIn(word, said["active"])
        self.assertIn("2 vistas", said["changed"])
        self.assertIn("sem confirmação", said["changed"])
        self.assertIn("unconfirmed", said["english"])
        self.assertEqual((said["expired"], said["remaining"], said["submitted"], said["mark"]), ("", 1, [], None))


if __name__ == "__main__":
    unittest.main()
