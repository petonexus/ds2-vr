"""The shaders that wait for the next session, on the launcher's page and behind its button."""
import json
import os
import sys
import unittest
from pathlib import Path
from unittest import mock

sys.path[:0] = [str(Path(__file__).resolve().parents[1]), str(Path(__file__).resolve().parent)]
import gpu_meter
import machine
import shaders
import test_launcher
import test_launcher_page
from launcher import web

READY = {"driver": "621.47", "aside": False, "entries": 197517, "day": "2026-12-22"}


class Button(test_launcher.Served):
    def setUp(self):
        super().setUp()
        self.launcher.exe = self.launcher.lab / "DS2.exe"
        self.launcher.exe.write_bytes(b"the game")
        for change in (mock.patch.dict(os.environ, {shaders.SWITCH: "1"}), mock.patch.object(gpu_meter, "version", return_value="621.47")):
            change.start()
            self.addCleanup(change.stop)

    def test_the_page_says_what_is_ready_and_nothing_while_the_switch_is_off(self):
        with mock.patch.object(shaders, "facts", return_value=READY) as facts:
            self.assertEqual(self.launcher.state()["shaders"], READY)
            self.launcher.state()
            facts.assert_called_once()  # not at each look of the page
        with mock.patch.dict(os.environ, {shaders.SWITCH: "0"}):
            self.assertIsNone(self.launcher.state()["shaders"])
            self.assertFalse(self.launcher.prepare_shaders()["ok"])

    def test_the_button_prepares_only_without_a_game_and_its_answer_is_shown_at_once(self):
        with mock.patch.object(shaders, "prepare", return_value=READY) as prepare:
            self.assertEqual(self.launcher.prepare_shaders(), {"ok": True, "ready": True})
            self.assertEqual(self.launcher.state()["shaders"], READY)
            prepare.return_value = {**READY, "entries": None}
            self.assertEqual(self.launcher.prepare_shaders(), {"ok": True, "ready": False})
            prepare.side_effect = machine.Failed("the disk is full")
            self.assertEqual(self.launcher.prepare_shaders(), {"ok": False, "why": "The shaders could not be prepared."})
            prepare.reset_mock()
            self.assertEqual(self.call("POST", "/api/shaders", {}, token=None)[0], 403)
            prepare.assert_not_called()
            self.assertFalse(self.call("POST", "/api/shaders", {})[1]["ok"])
            prepare.assert_called_once()
            prepare.reset_mock()
            (self.launcher.lab / "active.json").write_text("{}")
            self.assertEqual(self.launcher.prepare_shaders(), {"ok": False, "why": "Close the game first."})
            prepare.assert_not_called()


@unittest.skipUnless(test_launcher_page.NODE, "the script of the page is run with node")
class Page(unittest.TestCase):
    run_page = test_launcher_page.Script.run_page

    def test_the_row_says_in_both_languages_what_waits_and_the_button_asks_once(self):
        said = self.run_page("""
          const now = () => [element('shaderrow').hidden, element('shadernote').textContent, element('shaders').disabled];
          const without = now()[0], seen = {};
          for (const language of ['en', 'pt-BR']) for (const [name, facts] of Object.entries({
              ready: READY, none: {...READY, entries: null, day: null}, aside: {...READY, aside: true, entries: null, day: null}})) {
            state.language = language; state.shaders = facts;
            await refresh();
            seen[name + ' ' + language] = now();
          }
          state.busy = 'a game session is active';
          await refresh();
          const engaged = now()[2];
          state.busy = '';
          await refresh();
          const asked = element('shaders').onclick();
          const during = now();
          element('shaders').onclick();
          await asked;
          console.log(JSON.stringify({without, seen, engaged, during, after: now()[2],
            asked: calls.filter(call => call.path === '/api/shaders').length}));""".replace("READY", json.dumps(READY)))
        self.assertTrue(said["without"])
        self.assertEqual((said["engaged"], said["after"], said["asked"]), (True, False, 1))
        self.assertEqual(said["during"][1:], ["Verificando os shaders. Isso pode levar alguns segundos.", True])
        texts = {name: row[1] for name, row in said["seen"].items()}
        self.assertEqual(len(set(texts.values())), 6)
        self.assertRegex(texts["ready en"], r"^197,517 ready · December 22 · driver 621[.]47[.]")
        self.assertRegex(texts["ready pt-BR"], r"^197[.]517 prontos · 22 de dezembro · driver 621[.]47[.]")

    def test_every_text_of_the_row_is_in_portuguese(self):
        page, copy = web.PAGE.read_text(encoding="utf-8"), json.loads(web.PORTUGUESE.read_text(encoding="utf-8"))
        part = page[page.index("let compiled = null"):page.index("let imageExpires")]
        texts = test_launcher_page.re.findall(r"'([A-Z{][^']{12,})'", part)
        self.assertGreater(len(texts), 5)
        self.assertEqual({text for text in texts if text not in copy}, set())
        for text in ("The shaders could not be prepared.", "Close the game first."):
            self.assertIn(text, copy)


if __name__ == "__main__":
    unittest.main()
