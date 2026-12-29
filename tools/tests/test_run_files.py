"""The files of a headset run: the checklist the mod marks and the fit the player changes, in and out of the private profile."""
import contextlib
import io
import json
import shutil
import sys
import tempfile
import unittest
from pathlib import Path
from unittest import mock

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
import machine
import run_files
from commands import game as game_command

ITEMS = [{"id": "walk", "text": "Walk where the headset looks", "mark": None},
         {"id": "hands", "text": "The hands follow the controllers", "mark": None}]
LIST = {"title": "Headset test, 18 December", "items": ITEMS}


def write(path, data):
    path.parent.mkdir(parents=True, exist_ok=True)
    path.write_text(data if isinstance(data, str) else json.dumps(data), encoding="utf-8")
    return path


class Folder(unittest.TestCase):
    def setUp(self):
        temp = tempfile.TemporaryDirectory(prefix="ds2vr-run-files-test-")
        self.addCleanup(temp.cleanup)
        self.root = Path(temp.name).resolve()
        self.lab = self.root / "lab"
        self.lab.mkdir()


class Lists(Folder):
    def test_a_good_list_is_kept_with_every_mark_written_out(self):
        item = {"id": "walk", "text": "Walk"}
        self.assertEqual(run_files.check({"title": "T", "items": [item]}), {"title": "T", "items": [dict(item, mark=None)]})
        for mark in ("ok", "not ok"):
            run_files.check({"title": "T", "items": [dict(item, mark=mark)]})

    def test_what_to_do_what_to_see_and_the_drawings_are_kept(self):
        item = {"id": "map", "text": "The map", "mark": None, "do": "Close both grips", "see": "It grows", "see_pt_br": "Ele cresce", "art": ["MapBoth"]}
        self.assertEqual(run_files.check({"title": "T", "items": [dict(item, more=1)]}), {"title": "T", "items": [item]})
        self.assertEqual(run_files.check({"title": "T", "items": [dict(item, do=None, art=[])]})["items"][0].keys(), {"id", "text", "mark", "see", "see_pt_br"})
        for wrong in ({"do": 5}, {"see": ["a"]}, {"art": "MapBoth"}, {"art": ["a"] * 4}, {"art": [1]}):
            with self.subTest(wrong), self.assertRaisesRegex(machine.Failed, "item 1"):
                run_files.check({"title": "T", "items": [dict(item, **wrong)]})

    def test_both_languages_are_kept_and_a_blank_one_is_none(self):
        item = {"id": "map", "text": "The map", "text_pt_br": "O mapa", "mark": None}
        both = {"title": "Test", "title_pt_br": "Teste", "items": [item]}
        self.assertEqual(run_files.check(both), both)
        self.assertEqual(run_files.command(self.lab, str(write(self.root / "mine.json", both)))["items"], 1)
        self.assertEqual(run_files.command(self.lab), both, "the kept list has both")
        blank = {"title": "Test", "title_pt_br": " ", "items": [dict(item, text_pt_br="")]}
        self.assertEqual(run_files.check(blank), {"title": "Test", "items": [{"id": "map", "text": "The map", "mark": None}]})
        self.assertEqual(run_files.signed(blank, "0123abcd")["title_pt_br"], " ", "a build alone is no title")
        for wrong in (dict(both, title_pt_br=5), dict(both, items=[dict(item, text_pt_br=5)])):
            with self.assertRaises(machine.Failed):
                run_files.check(wrong)

    def test_a_list_the_mod_could_not_read_is_refused_with_the_reason(self):
        item = ITEMS[0]
        many = [{"id": f"i{n}", "text": "t", "mark": None} for n in range(41)]
        bad = {"not an object": [], "no title": {"items": [item]}, "blank title": {"title": " ", "items": [item]},
               "no items": {"title": "T", "items": []}, "items not a list": {"title": "T", "items": item},
               "41 items": {"title": "T", "items": many}, "item not an object": {"title": "T", "items": ["walk"]},
               "id missing": {"title": "T", "items": [{"text": "t"}]}, "text not text": {"title": "T", "items": [dict(item, text=5)]},
               "mark is yes": {"title": "T", "items": [dict(item, mark="yes")]},
               "mark is true": {"title": "T", "items": [dict(item, mark=True)]}}
        for why, data in bad.items():
            with self.subTest(why), self.assertRaises(machine.Failed):
                run_files.check(data)
        with self.assertRaisesRegex(machine.Failed, "walk"):
            run_files.check({"title": "T", "items": [item, dict(item, text="again")]})
        run_files.check({"title": "T", "items": many[:40]})

    def test_the_command_stores_the_list_for_the_next_opening_and_alone_prints_it(self):
        source = write(self.root / "mine.json", LIST)
        self.assertEqual(run_files.command(self.lab, str(source)), {"ok": True, "title": LIST["title"], "items": 2})
        self.assertEqual(json.loads((self.lab / "checklist.json").read_text()), LIST)
        self.assertEqual(run_files.command(self.lab), LIST)
        with self.assertRaises(machine.Failed):
            run_files.command(self.lab, "one", "two")

    def test_a_bad_file_is_not_stored_and_does_not_replace_the_list_before(self):
        run_files.command(self.lab, str(write(self.root / "mine.json", LIST)))
        for name, text in (("broken.json", "{"), ("list.json", "[]"), ("empty.json", {"title": "T", "items": []})):
            with self.assertRaises(machine.Failed):
                run_files.command(self.lab, str(write(self.root / name, text)))
        with self.assertRaises(machine.Failed):
            run_files.command(self.lab, str(self.root / "missing.json"))
        self.assertEqual(run_files.command(self.lab), LIST)

    def test_without_a_stored_list_the_command_says_so(self):
        with self.assertRaisesRegex(machine.Failed, "no checklist"):
            run_files.command(self.lab)

    def test_it_is_a_command_of_game_that_never_asks_the_game(self):
        source = write(self.root / "mine.json", LIST)
        for words, items in (((str(source),), 2), ((), None)):
            out = io.StringIO()
            with mock.patch.object(machine, "local_settings", return_value={"lab_dir": str(self.lab)}), \
                    contextlib.redirect_stdout(out), mock.patch.object(game_command.game, "ask", side_effect=AssertionError):
                self.assertEqual(game_command.run("checklist", *words), 0)
            self.assertEqual(json.loads(out.getvalue()).get("items"), items or LIST["items"])


class Files(Folder):
    def setUp(self):
        super().setUp()
        self.folder = self.root / "profile/AppData/Local/ds2vr"
        self.run_dir = self.root / "run"
        self.run_dir.mkdir()

    def test_next_opening_gets_both_marks_and_an_intentional_clear(self):
        kept = write(self.lab / "checklist.json", LIST)
        marked = dict(LIST, items=[dict(ITEMS[0], mark="ok"), dict(ITEMS[1], mark="not ok")])
        progress = run_files.bring_in(self.lab, self.folder)
        path = write(self.folder / kept.name, marked)
        progress.sync(run_files.load(path))
        self.assertEqual(run_files.load(kept), marked)
        run_files.take_out(self.lab, self.run_dir, self.folder, progress)
        other = self.root / "another"
        again = run_files.bring_in(self.lab, other)
        self.assertEqual(run_files.load(other / kept.name), marked)
        cleared = dict(marked, items=[ITEMS[0], marked["items"][1]])
        write(other / kept.name, cleared)
        run_files.take_out(self.lab, self.run_dir, other, again)
        self.assertEqual(run_files.load(kept), cleared)

    def test_the_title_in_the_game_names_the_build_and_the_kept_list_does_not(self):
        words = {"title_pt_br": "Teste", "items": [dict(ITEMS[0], text_pt_br="Um"), ITEMS[1]]}
        kept = write(self.lab / "checklist.json", LIST | words)
        for build in ("0123abcd", "0123abcd+"):
            with self.subTest(build):
                progress = run_files.bring_in(self.lab, self.folder, build)
                shown = json.loads((self.folder / kept.name).read_text(encoding="utf-8"))
                self.assertEqual((shown["title"], shown["title_pt_br"]), (f"{LIST['title']} [{build}]", f"Teste [{build}]"))
                mark = "ok" if build.endswith("+") else "not ok"
                write(self.folder / kept.name, shown | {"items": [dict(shown["items"][0], mark=mark), ITEMS[1]]})
                run_files.take_out(self.lab, self.run_dir, self.folder, progress)
                self.assertEqual(json.loads(kept.read_text(encoding="utf-8")),
                                 LIST | words | {"items": [dict(words["items"][0], mark=mark), ITEMS[1]]})
                self.assertIn(build, json.loads((self.run_dir / kept.name).read_text(encoding="utf-8"))["title"])  # the run's own copy keeps it

    def test_the_build_is_the_commit_and_a_plus_for_changes_in_what_it_is_made_from(self):
        import bench_data
        for commit, files, says in (("0123abcd" * 5, [], "0123abcd"), ("0123abcd" * 5, ["lab/trials/mine.py", "docs/LIVE.md"], "0123abcd"),
                                    ("0123abcd" * 5, ["docs/LIVE.md", "src/core/ideas.h"], "0123abcd+"), (None, None, ""), ("(initial)", [], "")):
            with self.subTest(commit=commit, files=files), mock.patch.object(bench_data, "revision", return_value={"commit": commit, "files": files}):
                self.assertEqual(run_files.sign(self.root), says)

    def test_a_damaged_last_write_cannot_destroy_the_last_valid_marks(self):
        kept = write(self.lab / "checklist.json", LIST)
        progress = run_files.bring_in(self.lab, self.folder)
        marked = dict(LIST, items=[dict(ITEMS[0], mark="ok"), ITEMS[1]])
        progress.sync(marked)
        write(self.folder / kept.name, '{"title":')
        with contextlib.redirect_stdout(io.StringIO()):
            run_files.take_out(self.lab, self.run_dir, self.folder, progress)
        self.assertEqual(run_files.load(kept), marked)

    def test_merge_by_id_preserves_edits_reordering_and_another_list(self):
        kept = write(self.lab / "checklist.json", LIST)
        progress = run_files.bring_in(self.lab, self.folder)
        marked = dict(LIST, items=[dict(i, mark="ok") for i in ITEMS])
        changed = dict(ITEMS[1], text="New task")
        write(kept, dict(LIST, items=[changed, ITEMS[0]]))
        progress.sync(marked)
        self.assertEqual(run_files.load(kept)["items"], [changed, marked["items"][0]])
        replaced = dict(LIST, title="Another list")
        write(kept, replaced)
        progress.sync(dict(LIST, items=[dict(i, mark="not ok") for i in ITEMS]))
        self.assertEqual(run_files.load(kept), replaced)

    def test_a_mark_for_one_portuguese_text_is_none_for_another(self):
        both = {"title": "Test", "title_pt_br": "Teste", "items": [dict(ITEMS[0], text_pt_br="Conferir A"), dict(ITEMS[1], text_pt_br="As mãos")]}
        kept = write(self.lab / "checklist.json", both)
        progress = run_files.bring_in(self.lab, self.folder, "0123abcd")
        changed = dict(both, items=[dict(both["items"][0], text_pt_br="Conferir B"), both["items"][1]])
        write(kept, changed)
        shown = json.loads((self.folder / kept.name).read_text(encoding="utf-8"))
        progress.sync(run_files.check(dict(shown, items=[dict(item, mark="ok") for item in shown["items"]])))
        self.assertEqual(run_files.load(kept), dict(changed, items=[changed["items"][0], dict(both["items"][1], mark="ok")]))

    def test_saved_edits_and_a_locked_destination_survive(self):
        kept = write(self.lab / "checklist.json", LIST)
        progress = run_files.bring_in(self.lab, self.folder)
        write(kept, dict(LIST, items=[dict(ITEMS[0], mark="not ok"), ITEMS[1]]))
        marked = dict(LIST, items=[dict(i, mark="ok") for i in ITEMS])
        with mock.patch.object(run_files.saves, "write_atomic", side_effect=PermissionError("busy")), \
                contextlib.redirect_stdout(io.StringIO()):
            progress.sync(marked)
        progress.sync(marked)
        self.assertEqual([i["mark"] for i in run_files.load(kept)["items"]], ["not ok", "ok"])

    def test_both_files_go_into_the_log_folder_of_the_game(self):
        write(self.lab / "checklist.json", LIST)
        write(self.lab / "fit.json", {"hand.distance": 0.4})
        run_files.bring_in(self.lab, self.folder)
        self.assertEqual(json.loads((self.folder / "checklist.json").read_text()), LIST)
        self.assertEqual(json.loads((self.folder / "fit.json").read_text()), {"hand.distance": 0.4})

    def test_a_file_the_lab_does_not_have_is_not_made_up(self):
        run_files.bring_in(self.lab, self.folder)
        self.assertFalse(self.folder.exists())
        write(self.lab / "fit.json", {"hand.distance": 0.4})
        run_files.bring_in(self.lab, self.folder)
        self.assertEqual([path.name for path in self.folder.iterdir()], ["fit.json"])

    def test_a_file_that_cannot_be_copied_is_told_and_the_other_still_goes(self):
        write(self.lab / "checklist.json", LIST)
        write(self.lab / "fit.json", {"hand.distance": 0.4})
        real = shutil.copyfile

        def copy(source, target):
            if Path(source).name == "checklist.json":
                raise PermissionError("locked")
            return real(source, target)

        with mock.patch.object(run_files.shutil, "copyfile", copy), contextlib.redirect_stdout(io.StringIO()) as said:
            run_files.bring_in(self.lab, self.folder)
        self.assertIn("checklist.json", said.getvalue())
        self.assertTrue((self.folder / "fit.json").is_file())

    def test_what_the_player_marked_goes_to_the_run_and_what_he_changed_to_the_lab(self):
        marked = dict(LIST, items=[dict(ITEMS[0], mark="ok"), dict(ITEMS[1], mark="not ok")])
        write(self.folder / "checklist.json", marked)
        write(self.folder / "fit.json", {"hand.distance": 0.5})
        write(self.lab / "fit.json", {"hand.distance": 0.4})
        run_files.take_out(self.lab, self.run_dir, self.folder)
        self.assertEqual(json.loads((self.run_dir / "checklist.json").read_text()), marked)
        self.assertEqual(json.loads((self.lab / "fit.json").read_text()), {"hand.distance": 0.5})

    def test_a_fit_that_is_not_whole_never_replaces_the_one_the_player_has(self):
        write(self.lab / "fit.json", {"hand.distance": 0.4})
        write(self.folder / "checklist.json", LIST)
        for content in (b"{", b"", b"[1]", b"null", b"\xff\xfe{", b'{"a": "text"}', b'{"a": [1]}', b'{"a": {"b": 1}}', b'{"a": true}',
                        b'{"a": null}', b'{"a": NaN}', b'{"a": 1, "b": "2"}', b'{"tips_learned": 3}', b'{"tips_learned": {"Gun RightGrip": 3}}',
                        b'{"tips_learned": {"Gun RightGrip": [3]}}', b'{"tips_learned": {"Gun RightGrip": [3, "20813"]}}', b'{"a": 1, "tips_learned": {"Gun Ri'):
            with self.subTest(content):
                (self.folder / "fit.json").write_bytes(content)
                with contextlib.redirect_stdout(io.StringIO()):
                    run_files.take_out(self.lab, self.run_dir, self.folder)
                self.assertEqual(json.loads((self.lab / "fit.json").read_text()), {"hand.distance": 0.4})
        self.assertEqual(json.loads((self.run_dir / "checklist.json").read_text()), LIST)  # the other file went all the same

    def test_a_flat_object_of_numbers_is_kept_as_it_stands(self):
        for content in ('{"hand.distance": 0.5, "eyes": 2, "turn": -3e-2}', "{}"):
            with self.subTest(content):
                write(self.folder / "fit.json", content)
                run_files.take_out(self.lab, self.run_dir, self.folder)
                self.assertEqual((self.lab / "fit.json").read_text(), content)

    def test_what_he_learned_of_the_tutorial_comes_back_with_the_rest_of_his_settings(self):
        """As the game left it on 26 December 2026, when the lab kept the old file and three of his settings were gone."""
        write(self.lab / "fit.json", {"camera_height_cm": 20})
        text = ('{\n  "version": 4,\n  "camera_height_cm": 20,\n  "shoulders_lower_cm": 1,\n  "breath_pace_percent": 40,\n  "run_pace_percent": 30,\n'
                '  "tips_learned": {"Board Turbo": [3, 20814], "Board BoardJump": [3, 20814], "Cargo ThrowBox": [2, 20814]}\n}\n')
        write(self.folder / "fit.json", text)
        run_files.take_out(self.lab, self.run_dir, self.folder)
        self.assertEqual((self.lab / "fit.json").read_text(), text)

    def test_a_game_that_wrote_nothing_leaves_nothing_behind_and_no_error(self):
        run_files.take_out(self.lab, self.run_dir, self.folder)
        self.assertEqual(list(self.run_dir.iterdir()) + list(self.lab.iterdir()), [])


if __name__ == "__main__":
    unittest.main()
