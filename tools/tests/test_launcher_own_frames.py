"""The mod's own frames in the launcher: what the page asks and what an opening accepts."""
import sys
import unittest
from pathlib import Path

sys.path[:0] = [str(Path(__file__).resolve().parents[1]), str(Path(__file__).resolve().parent)]
import test_launcher
import test_launcher_page
from launcher import web


class Opening(test_launcher.Served):
    open_at = test_launcher.Opening.open_at

    def test_the_choice_is_a_plain_yes_and_needs_no_other(self):
        self.assertFalse(self.open_at(own_frames=1)["ok"])
        self.assertFalse(self.calls.asked)
        self.assertEqual(self.open_at(own_frames=True), {"ok": True})
        self.assertIs(self.calls.own_frames, True)
        self.assertNotIn('id="middle"', web.PAGE.read_text(encoding="utf-8"))


@unittest.skipUnless(test_launcher_page.NODE, "the script of the page is run with node")
class Page(unittest.TestCase):
    run_page = test_launcher_page.Script.run_page

    def test_each_profile_is_shown_and_only_the_one_confirmed_reaches_the_game(self):
        for index, name in enumerate(("Balanced", "Quality", "Performance")):
            with self.subTest(name):
                said = self.run_page("""
                  await element('picture-' + state.defaults.picture).onclick();
                  const shown = element('picture-' + state.defaults.picture).className;
                  element('begin').onclick();
                  const question = element('ask').textContent;
                  await element('picture-' + (state.defaults.picture + 1) % 3).onclick();
                  await element('confirm').onclick();
                  console.log(JSON.stringify({shown, question, request:sent()[0]}));
                """, defaults={"picture": index})
                self.assertEqual(said["shown"], "tile on")
                self.assertIn("Native Framegen", said["question"])
                self.assertIn(name, said["question"])
                self.assertEqual(said["request"]["picture"], index)
                self.assertTrue(said["request"]["own_frames"])
                self.assertFalse({"flow", "tracking", "ofxr", "one_eye"} & said["request"].keys())

    def test_no_generator_keeps_the_previous_profile_but_never_applies_it(self):
        said = self.run_page("""
          await element('picture-2').onclick();
          await element('mode-none').onclick();
          const hidden = [element('comparenote').hidden, element('profiles').hidden, element('halfrow').hidden];
          element('begin').onclick();
          const question = element('ask').textContent;
          await element('confirm').onclick();
          await element('mode-mod').onclick();
          console.log(JSON.stringify({hidden, question, request:sent()[0], restored:element('picture-2').className}));
        """)
        self.assertEqual(said["hidden"], [True, True, False])
        self.assertIn("Native without Framegen", said["question"])
        self.assertNotIn("Performance", said["question"])
        self.assertFalse({"own_frames", "picture", "flow", "tracking", "ofxr"} & said["request"].keys())
        self.assertEqual(said["restored"], "tile on")

    def test_migration_is_explained_once_and_never_starts_the_game(self):
        said = self.run_page("""
          const first = [mode(), element('migration').hidden, element('quality').value];
          await element('acknowledge').onclick();
          await refresh();
          console.log(JSON.stringify([first, element('migration').hidden, sent(),
            calls.filter(call => call.path === '/api/choice').map(call => JSON.parse(call.options.body))]));
        """, defaults={"mode": "none", "legacy_ofxr": True, "quality": "detail"})
        self.assertEqual(said, [["none", False, "detail"], True, [], [{"mode": "none", "quality": "detail"}]])


if __name__ == "__main__":
    unittest.main()
