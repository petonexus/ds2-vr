"""The trials of the player's room, against the fake game."""
import sys
import unittest
from pathlib import Path

sys.path[:0] = [str(Path(__file__).resolve().parents[i]) for i in (1, 0)]

import room_trial
from fake_room import RoomPlayer
import stage
import trial


class RoomTrials(unittest.TestCase):
    def test_caption_evidence_keeps_same_button_offers_apart(self):
        room = {"shown": True, "interface": True, "action": 307, "marks": 2, "marks_at": [[307, 0, 1, 1], [307, 1, 1, 1]],
                "focus_mask": 2, "sleep_mask": 1, "pack_mask": 2, "named_marks": 2, "sleep_frames": 4, "pack_frames": 0}
        self.assertEqual(room_trial.caption_evidence(room), {"focus": [1], "sleep": [0], "pack": [1],
                                                            "named_marks": 2, "sleep_frames": 4, "pack_frames": 0})
        self.assertEqual(room_trial.caption_evidence(dict(room, focus_mask=3))["focus"], [0, 1])
        self.assertEqual(room_trial.caption_evidence(dict(room, sleep_mask=0, pack_mask=0))["pack"], [])
        self.assertEqual(room_trial.caption_evidence(dict(room, shown=False)), {})
        self.assertEqual(room_trial.caption_evidence(dict(room, interface=False)), {})
        self.assertEqual(room_trial.caption_evidence({"shown": True, "interface": True, "action": 307}), {})

    def test_marks_answer_to_the_look_over_a_body_that_fits(self):
        player = RoomPlayer()
        trial.load("room")(player.stage)
        self.assertEqual(player.pictures, ["rest-ahead", "rest-left", "rest-right", "rest-down", "mark-1", "mark-2", "mark-3"])
        self.assertNotIn("restore_private_scene", player.stage.context)
        noted = {key: value for call in player.stage.note.call_args_list for key, value in call.kwargs.items()}
        self.assertEqual(noted["room_aim"], [{"action": 307, "metres": 2.0, "under_deg": 4.3}, {"action": 309, "metres": 2.0, "under_deg": 4.3},
                                             {"action": 311, "metres": 2.0, "under_deg": 3.6}], "how far the game's aim is off")

    def test_a_head_far_above_the_shoulders_fails(self):
        player = RoomPlayer(fault="high_head")
        with self.assertRaisesRegex(stage.Failed, "the view faces ahead of the body: 90"):
            trial.load("room")(RoomPlayer(fault="beside").stage)
        with self.assertRaisesRegex(stage.Failed, "over the shoulders of their own body"):
            trial.load("room")(player.stage)
        self.assertEqual(len(player.pictures), 7, "but not before a person has the pictures")

    def test_marks_must_come_be_named_and_be_drawn(self):
        for fault, reason in (("marks_hidden", "with the room's interface"), ("words_never_come", "what to press"),
                              ("always_the_first", "answers to the look"), ("not_drawn", "drawn over both eyes")):
            with self.subTest(fault=fault), self.assertRaisesRegex(stage.Failed, reason):
                trial.load("room")(RoomPlayer(fault=fault).stage)

    def test_another_scene_or_an_old_build_is_not_the_mods_fault(self):
        for player in (RoomPlayer(place=None), RoomPlayer(fault="old_build")):
            with self.assertRaises(stage.Broken):
                trial.load("room")(player.stage)

    def test_each_choice_has_its_button_and_goes_over_the_flat_screen_to_the_next_place(self):
        player = RoomPlayer()
        trial.load("roommove")(player.stage)
        notes = {key: value for call in player.stage.note.call_args_list for key, value in call.kwargs.items()}
        self.assertEqual([(visit["from"], visit["action"], visit["to"]) for visit in notes["room_visits"]],
                         [(0, 307, 1), (1, 308, 4), (4, 310, 0), (0, 309, 0), (0, 311, 3), (3, 309, None)])
        self.assertEqual([visit["pages"] for visit in notes["room_visits"]], [[], [[41]], [], [], [], []])
        self.assertEqual(notes["room_other_buttons"], {1: [313], 4: [320]})
        self.assertEqual(player.flat_pictures, ["after-2-page-1"])
        self.assertTrue(player.stage.context["restore_private_scene"])

    def test_the_walk_belongs_to_the_flat_screen(self):
        with self.assertRaisesRegex(stage.Failed, "the flat screen while the body gets up"):
            trial.load("roommove")(RoomPlayer(fault="walks_in_first_person").stage)

    def test_a_button_that_does_nothing_is_for_a_person_to_read(self):
        with self.assertRaisesRegex(stage.Unknown, "read the button"):
            trial.load("roommove")(RoomPlayer(fault="another_button").stage)

    def test_a_page_that_stays_open_is_for_a_person_to_read(self):
        with self.assertRaisesRegex(stage.Unknown, "B does not close the pages"):
            trial.load("roommove")(RoomPlayer(fault="page_stays").stage)

    def test_the_way_out_is_found_or_said_to_be_missing(self):
        trial.load("roomout")(RoomPlayer().stage)
        player = RoomPlayer()
        player.LEADS = {**player.LEADS, (3, 309): 0}
        with self.assertRaisesRegex(stage.Unknown, "no choice led out"):
            trial.load("roomout")(player.stage)

    def test_the_loading_screen_on_the_way_out_is_waited_out(self):
        player = RoomPlayer()
        player.loads = 100
        trial.load("roomout")(player.stage)
        self.assertEqual((player.place_now, player.flat_pictures), (None, ["after-2-page-1"]))
        player = RoomPlayer()
        player.loads = 400
        with self.assertRaisesRegex(stage.Failed, "first person where the choice ends"):
            trial.load("roomout")(player.stage)

    def test_a_scene_after_the_loading_screen_is_skipped(self):
        player = RoomPlayer()
        player.loads, player.scene = 45, True
        trial.load("roomout")(player.stage)
        self.assertEqual((player.place_now, player.scene), (None, False))
        notes = {key: value for call in player.stage.note.call_args_list for key, value in call.kwargs.items()}
        self.assertEqual((len(notes["room_scene_skips"]), notes["room_scene_skips"][0]["states"], notes["room_scene_skips"][0]["after"]), (1, [6], []))
        self.assertTrue(all(row["pages"] for row in notes["room_scene"]["pause"]), "the game's own pause stays")
        self.assertEqual(notes["room_scene"]["pause_left"], [])

    def test_what_is_measured_in_the_scene_is_not_the_way_outs_time(self):
        player = RoomPlayer()
        player.loads, player.scene = 45, True

        def measured(stage, name):  # longer than the way out may take, and the scene ends meanwhile
            player.time += 80
            player.scene, player.walks_until = False, player.time + player.WALKS

        room_trial.change_place(player.stage, most=12, leave=True, scene=measured)
        self.assertIsNone(player.place_now)

    def test_a_pause_that_did_not_open_is_not_opened_by_the_press_that_closes_it(self):
        player = RoomPlayer(fault="slow_pause")
        player.loads, player.scene = 45, True
        trial.load("roomout")(player.stage)
        notes = {key: value for call in player.stage.note.call_args_list for key, value in call.kwargs.items()}
        self.assertEqual(([row["pages"] for row in notes["room_scene"]["pause"]], notes["room_scene"]["pause_left"]), ([[]] * 8, []))

    def test_a_scene_that_asks_is_answered_and_skipped_on(self):
        player = RoomPlayer()
        player.loads, player.scene, player.asks = 45, True, True
        trial.load("roomout")(player.stage)
        notes = {key: value for call in player.stage.note.call_args_list for key, value in call.kwargs.items()}
        self.assertEqual([(row["after"], "answered" in row) for row in notes["room_scene_skips"]], [([6], True), ([], False)])

    def test_a_film_after_the_scene_is_skipped_too(self):
        player = RoomPlayer()
        player.loads, player.scene, player.film_after = 45, True, True
        trial.load("roomout")(player.stage)
        notes = {key: value for call in player.stage.note.call_args_list for key, value in call.kwargs.items()}
        self.assertEqual([row["states"] for row in notes["room_scene_skips"]], [[6], [19]])

    def test_a_stretch_that_is_played_is_no_scene_and_says_what_the_game_draws(self):
        """As in run S053: after the scene he walks, and the game's mirror keeps the flat screen."""
        player = RoomPlayer(fault="mirror_drawn")
        player.loads, player.scene, player.mirror = 45, True, 1
        with self.assertRaisesRegex(stage.Failed, "in a stretch that is played.*'views': 2"):
            trial.load("roomout")(player.stage)
        notes = {key: value for call in player.stage.note.call_args_list for key, value in call.kwargs.items()}
        self.assertEqual((notes["room_stretch"]["states"], notes["room_stretch"]["views"], len(notes["room_scene_skips"])), ([33], 2, 1))
        self.assertEqual(sum(name.endswith("-stretch") for name in player.flat_pictures), 1)

    def test_a_mirror_outside_is_held_back_for_first_person_and_comes_with_the_switch(self):
        player = RoomPlayer()
        player.mirror = 1
        trial.load("roomout")(player.stage)
        notes = {key: value for call in player.stage.note.call_args_list for key, value in call.kwargs.items()}
        self.assertEqual((notes["room_mirror"], notes["room_mirror_drawn"]["views"], notes["room_mirror_told"], player.rests), ({"surfaces": 1, "rests": True}, 2, True, True))
        self.assertTrue(player.flat_pictures[-1].endswith("-mirror") and any(name.endswith("-no-mirror") for name in player.pictures))
        player = RoomPlayer(fault="switch_stuck")
        player.mirror = 1
        with self.assertRaisesRegex(stage.Failed, "the switch gives the game its mirror back"):
            trial.load("roomout")(player.stage)

    def test_a_mirror_too_far_to_be_drawn_says_nothing_and_fails_nothing(self):
        player = RoomPlayer()
        player.mirror, player.far = 1, True
        trial.load("roomout")(player.stage)
        notes = {key: value for call in player.stage.note.call_args_list for key, value in call.kwargs.items()}
        self.assertEqual((notes["room_mirror_told"], notes["room_mirror_drawn"]["views"], player.rests, player.shown), (False, 1, True, "eyes"))

    def test_a_scene_that_stays_ends_the_way_out_early(self):
        player = RoomPlayer(fault="scene_stays")
        player.loads, player.scene = 45, True
        with self.assertRaisesRegex(stage.Unknown, "does not end the scene"):
            trial.load("roomout")(player.stage)
        self.assertLess(player.time, 200)

    def test_the_way_out_may_share_its_button_stand_far_aside_and_come_after_a_talk(self):
        for talks, marks, leads in ((False, ((0, 0, 309), (40, 0, 307), (-96, 0, 307)), {(0, 309): 0, (0, 307): 0}),
                                    (True, ((0, 0, 307), (-96, 0, 309)), {(0, 309): None})):
            with self.subTest(talks=talks):
                player = RoomPlayer(talks=talks)
                player.PLACES, player.LEADS = {0: (.21, marks)}, leads
                if not talks:  # both have Y, and only the far one leads out
                    looked = player.looked
                    player.presses_at = lambda: player.turned[0] < -60 and looked() == 307
                trial.load("roomout")(player.stage)
                self.assertIsNone(player.place_now)

    def test_the_setting_in_the_panel_takes_the_flat_screen_and_gives_it_back(self):
        player = RoomPlayer()
        trial.load("roomflat")(player.stage)
        self.assertEqual((player.wanted, player.panel.open, player.place_now), (True, False, 0))
        self.assertEqual((player.pictures, player.flat_pictures), (["panel", "back"], ["off"]))
        for fault, reason in (("deaf", "once the setting is off"), ("no_panel", "the VR panel opens in the room"), ("leaks", "chose nothing in the room")):
            player = RoomPlayer(fault=fault)
            with self.subTest(fault=fault), self.assertRaisesRegex(stage.Failed, reason):
                trial.load("roomflat")(player.stage)
            self.assertTrue(player.wanted, "a trial that fails leaves the setting on for the next one")

    def test_the_menu_gives_the_room_back(self):
        player = RoomPlayer()
        trial.load("roommenu")(player.stage)
        self.assertEqual(player.flat_pictures, ["menu"])
        with self.assertRaisesRegex(stage.Failed, "opens the terminal that the game offers"):
            trial.load("roommenu")(RoomPlayer(fault="menu_refused").stage)
        with self.assertRaisesRegex(stage.Unknown, "opens nothing here"):
            trial.load("roommenu")(RoomPlayer(fault="menu_refused", place=1).stage)
        with self.assertRaisesRegex(stage.Failed, "faces the same way from the body after the menu: 0 and 90"):
            trial.load("roommenu")(RoomPlayer(fault="menu_turns").stage)

    def test_the_names_must_come_back_after_the_menu_and_stay(self):
        for fault, reason in (("names_lost", "the names at the place in first person"), ("names_go", "never had to give the place back")):
            with self.subTest(fault=fault), self.assertRaisesRegex(stage.Failed, reason):
                trial.load("roommenu")(RoomPlayer(fault=fault).stage)

    def test_the_talk_gives_the_room_back_with_its_names(self):
        player = RoomPlayer(talks=True)
        trial.load("roomtalk")(player.stage)
        notes = {key: value for call in player.stage.note.call_args_list for key, value in call.kwargs.items()}
        self.assertEqual((player.answered, len(notes["talk_answers"]), player.place_now), (1, 1, 0))
        self.assertEqual(player.pictures, ["after-ahead", "after-left", "after-right", "after-down"])
        self.assertTrue(player.stage.context["restore_private_scene"])
        with self.assertRaisesRegex(stage.Unknown, "nobody to talk to"):
            trial.load("roomtalk")(RoomPlayer(place=1).stage)

    def test_the_panel_costs_the_room_nothing(self):
        player = RoomPlayer()
        trial.load("roompanel")(player.stage)
        self.assertEqual((player.pictures, player.panel.open, player.room_pages, player.place_now), (["panel", "back"], False, [], 0))
        for fault, reason in (("no_panel", "the VR panel opens in the room"), ("panel_costs", "stay under the panel"),
                              ("leaks", "the names at the place in first person")):
            with self.subTest(fault=fault), self.assertRaisesRegex(stage.Failed, reason):
                trial.load("roompanel")(RoomPlayer(fault=fault).stage)

    def test_the_terminal_is_asked_for_at_the_wrist_and_nowhere_else(self):
        player = RoomPlayer()
        trial.load("roomring")(player.stage)
        self.assertEqual((player.pictures, player.flat_pictures, player.asked_at_ring), (["ahead", "back"], ["wrist", "terminal"], 1))
        for fault, reason in (("prompt_stays", "own prompt is out of the picture"), ("words_always", "with the hands at rest"),
                              ("any_touch", "that he does not look at opens nothing"), ("deaf_ring", "the terminal")):
            with self.subTest(fault=fault), self.assertRaisesRegex(stage.Failed, reason):
                trial.load("roomring")(RoomPlayer(fault=fault).stage)

    def test_the_walk_through_the_ship_starts_on_foot(self):
        trial.load("shipwalk")(RoomPlayer(place=None).stage)
        with self.assertRaisesRegex(stage.Broken, "not at a place"):
            trial.load("shipwalk")(RoomPlayer().stage)


if __name__ == "__main__":
    unittest.main()
