import json
import re
import sys
import tempfile
import unittest
from pathlib import Path
from unittest.mock import patch

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
import machine
from launcher import rehearsals


REQUIRED = {
    "alpha4-immersion": (
        "assisted-baseline physical-enable reload-angle reload-short reload-click rifle-158 reload-restore "
        "run-balance gloves-only board-pickup compass-mark room-action room-return",
        set(),
    ),
    "alpha-interactions": (
        "list-exit map-release case-cue case-return cargo-list-exit room-time ladder-head ladder-confirm "
        "board-start board-lean board-stick board-boost zipline",
        set(),
    ),
    "alpha-field": (
        "pico stereo timing reach balance list crystal aim reload ladder wrist room scan",
        set(),
    ),
    "alpha-continuity": (
        "scene-read scene-choice terminal zipline tower catapult mounted return reload pause counter crowd road lights",
        set(),
    ),
    "retest": ("board-exit body crouch wrist goal wheel two-hands reload punch grenade truck turn", set()),
    "play": ("view movement hands tools ride return", set()),
    "delivery": (
        "prepare accept route load status travel deploy cross drive encounter unload deliver resume",
        set(),
    ),
    "construction": ("inventory project choose aim adjust cancel place access bridge terminal complete resume", {"open-ground", "field-04"}),
    "clarity": ("baseline still turn detail return scale report", {"slope-2", "open-ground"}),
    "body-cargo": (
        "seams elbows lift manual-crouch shadow recenter-low strap-side case-contact case-spin carrier-prompt carrier-use",
        {"interior", "slope-2"},
    ),
    "board-water": (
        "ride-fit ride-height ride-fast dismount-dry dismount-wet water-height riverbed board-shadow road-particles",
        {"open-ground"},
    ),
    "truck-bike": (
        "truck-offer seat-height lever-grip lever-depth lever-recovery cab-return bike-contact bike-throttle",
        {"vehicle"},
    ),
    "route-controls": ("ladder-up ladder-down rope zipline-offer zipline-ride wade", {"slope-2"}),
    "tools": ("open browse cancel equip preview head hand dismiss stow deploy rungs anchor rope", {"slope-2"}),
    "weapon-detail": (
        "floor-weapon long-grip weight-aim ammo-empty ammo-reserve reload-visual grenade-pick grenade-throw "
        "punch-contact guard-dodge case-strike cover-mouth",
        {"slope-2"},
    ),
    "ambient-image": (
        "foliage sky-dome distant-change horizon-detail sky-flicker night-rain smooth-turn quiet-combat",
        {"open-ground", "slope-2"},
    ),
    "wrist-reading": ("glove-bars conditions priorities map-return missing", {"interior", "slope-2"}),
}
PANEL_TEXT = re.compile(r"[ -~\u00a0-\u00ff\u2013\u2014]+")
ITEM_ID = re.compile(r"[a-z][a-z0-9]*(?:-[a-z0-9]+)*")


class RehearsalCoverage(unittest.TestCase):
    def check_plan(self, name, plan):
        ids, scenes = REQUIRED[name]
        self.assertTrue(plan["ready"], name)
        self.assertCountEqual(plan["scenes"], scenes, name)
        for language in rehearsals.LANGUAGES:
            sheet = plan[language]
            self.assertEqual([item["id"] for item in sheet["items"]], ids.split(), name)
            self.assertIsNotNone(PANEL_TEXT.fullmatch(sheet["title"]), name)
            for item in sheet["items"]:
                self.assertIsNotNone(ITEM_ID.fullmatch(item["id"]), item["id"])
                self.assertIsNotNone(PANEL_TEXT.fullmatch(item["text"]), item["id"])
                self.assertIsNone(item["mark"], item["id"])

    def test_real_catalog_keeps_every_headset_check(self):
        catalog = rehearsals.catalog()
        for name in REQUIRED:
            with self.subTest(rehearsal=name):
                self.check_plan(name, catalog[name])

    def test_shorter_bilingual_fake_can_load_but_fails_required_coverage(self):
        name = "board-water"
        plan = rehearsals.catalog()[name]
        for language in rehearsals.LANGUAGES:
            plan[language]["items"] = [item for item in plan[language]["items"] if item["id"] != "dismount-wet"]
        with tempfile.TemporaryDirectory() as temp, patch.object(rehearsals, "SOURCES", Path(temp)):
            (Path(temp) / f"{name}.json").write_text(json.dumps(plan), encoding="utf-8")
            incomplete = rehearsals.catalog()[name]
            with self.assertRaisesRegex(AssertionError, "dismount-wet"):
                self.check_plan(name, incomplete)

    def test_fake_title_fits_in_characters_but_overflows_in_utf8(self):
        name = "wrist-reading"
        plan = rehearsals.catalog()[name]
        plan["pt-BR"]["title"] = "\u00e3" * 101
        with tempfile.TemporaryDirectory() as temp, patch.object(rehearsals, "SOURCES", Path(temp)):
            (Path(temp) / f"{name}.json").write_text(json.dumps(plan), encoding="utf-8")
            with self.assertRaisesRegex(machine.Failed, "truncate"):
                rehearsals.catalog()

    def test_fake_mismatched_id_fails_to_load(self):
        name = "truck-bike"
        plan = rehearsals.catalog()[name]
        plan["pt-BR"]["items"][0]["id"] = "another-check"
        with tempfile.TemporaryDirectory() as temp, patch.object(rehearsals, "SOURCES", Path(temp)):
            (Path(temp) / f"{name}.json").write_text(json.dumps(plan), encoding="utf-8")
            with self.assertRaisesRegex(machine.Failed, "same ordered IDs"):
                rehearsals.catalog()

    def test_fake_scene_and_unavailable_glyph_fail_the_catalog_contract(self):
        name = "ambient-image"
        plan = rehearsals.catalog()[name]
        plan["scenes"].append("unavailable-save")
        with self.assertRaises(AssertionError):
            self.check_plan(name, plan)
        plan["scenes"].pop()
        plan["en"]["items"][0]["text"] += " \u2192"
        with self.assertRaisesRegex(AssertionError, "foliage"):
            self.check_plan(name, plan)
