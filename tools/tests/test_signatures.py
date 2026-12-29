"""Every way the signature check can fail is shown here. The executables are tiny fakes made here, not the game."""
import hashlib
import random
import struct
import sys
import tempfile
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
import signatures
import machine

BASE = 0x1000  # where `.text` starts in the fake files
FIRST = ("First thing", "DE AD ?? EF")
SECOND = ("Second thing", "CA FE BA BE 00")
# What a hook map says about them, and where the fake `.text` holds them (see use()).
FIRST_ROW = ("First thing", "0x1010", FIRST[1], "in file")
SECOND_ROW = ("Second thing", "0x1050", SECOND[1], "verified")
MAP = "map.md"
TABLE = "src/decima/signatures.h"


def fake_exe(text, machine=0x8664, magic=0x20B, section=b".text"):
    """A 64-bit PE file whose `.text` holds `text`; a `.rdata` section follows it."""
    headers = bytearray(0x200)
    struct.pack_into("<H", headers, 0, 0x5A4D)
    struct.pack_into("<I", headers, 0x3C, 0x80)
    struct.pack_into("<I", headers, 0x80, 0x4550)
    struct.pack_into("<HH", headers, 0x84, machine, 2)
    struct.pack_into("<H", headers, 0x84 + 16, 0xF0)
    struct.pack_into("<H", headers, 0x98, magic)
    raw = len(text) + (-len(text) % 0x200)
    sections = ((section, len(text), BASE, raw, 0x200), (b".rdata", 0x10, BASE + 0x1000, 0x200, 0x200 + raw))
    for index, fields in enumerate(sections):  # name, VirtualSize, VirtualAddress, SizeOfRawData, PointerToRawData
        struct.pack_into("<8sIIII", headers, 0x188 + 40 * index, *fields)
    return bytes(headers) + text.ljust(raw, b"\0") + bytes(0x200)


def table_text(*rows):
    body = "".join(f'    {{"{name}", "{pattern}"}},\n' for name, pattern in rows)
    return f"inline constexpr Signature kSignatures[] = {{\n{body}}};\n"


def map_text(*rows):
    """rows: (name, rva, pattern, status)."""
    lines = ["# Map", "", "## Signatures", "", "| Item | RVA | Signature | Status | Found |", "|---|---|---|---|---|"]
    lines += [f"| `{name}` | `{rva}` | `{pattern}` | {status} | test |" for name, rva, pattern, status in rows]
    return "\n".join(lines + ["", "## Names", "", "| Area | Names |", "|---|---|", "| Camera | `Name` |"]) + "\n"


def both_in(text=None):
    """A `.text` of 0x100 bytes with FIRST at 0x10 and SECOND at 0x50, or `text`."""
    if text is not None:
        return text
    text = bytearray(b"\x11" * 0x100)
    text[0x10:0x14] = bytes.fromhex("DEAD00EF")
    text[0x50:0x55] = bytes.fromhex("CAFEBABE00")
    return bytes(text)


class Signatures(unittest.TestCase):
    def setUp(self):
        folder = tempfile.TemporaryDirectory()
        self.addCleanup(folder.cleanup)
        self.dir = Path(folder.name)
        self.use(table_text(FIRST, SECOND), map_text(FIRST_ROW, SECOND_ROW))

    def use(self, table, rows, text=None):
        """Writes the table, the map and a game folder with a DS2.exe that holds both signatures (or `text`)."""
        (self.dir / TABLE).parent.mkdir(parents=True, exist_ok=True)
        (self.dir / TABLE).write_text(table, encoding="utf-8")
        (self.dir / MAP).write_text(rows, encoding="utf-8")
        self.install(self.dir / "game", fake_exe(both_in(text)))

    def install(self, folder, content):
        """Puts DS2.exe in `folder` and makes the record know exactly that file as build 9.9."""
        folder.mkdir(parents=True, exist_ok=True)
        (folder / "DS2.exe").write_bytes(content)
        self.record = {"game": {"exe": "DS2.exe"}, "build": [{
            "version": "9.9", "size": len(content), "sha256": hashlib.sha256(content).hexdigest(), "hook_map": MAP}]}

    def run_check(self, settings=None):
        settings = {"game_dir": str(self.dir / "game")} if settings is None else settings
        return signatures.check(self.dir, self.record, settings, machine.identify_exe)

    def assert_fails(self, *expected, settings=None):
        with self.assertRaises(signatures.Mismatch) as caught:
            self.run_check(settings)
        for text in expected:
            self.assertIn(text, str(caught.exception))
        return str(caught.exception)

    # --- the executable ---

    def test_every_signature_that_matches_once_passes(self):
        self.assertRegex(self.run_check(), r"^\[  ok\] signatures: 2 match once in 9\.9 \(\d+\.\ds\)$")

    def test_a_signature_that_matches_nowhere_fails_and_is_named(self):
        self.use(table_text(FIRST, SECOND), map_text(FIRST_ROW, SECOND_ROW), text=b"\x11" * 0x100)
        error = self.assert_fails("First thing: no match", "Second thing: no match")
        self.assertNotIn("matches in", error)

    def test_a_signature_that_matches_twice_fails_and_is_named(self):
        text = bytearray(both_in())
        text[0x20:0x24] = bytes.fromhex("DEAD00EF")
        self.use(table_text(FIRST, SECOND), map_text(FIRST_ROW, SECOND_ROW), text=bytes(text))
        error = self.assert_fails("First thing: 2 matches in .text, at RVA 0x1010, 0x1020")
        self.assertNotIn("Second thing", error)

    def test_matches_that_overlap_count_as_several(self):
        self.use(table_text(("Run", "AA AA")), map_text(("Run", "0x1001", "AA AA", "in file")),
                 text=b"\x11\xAA\xAA\xAA\xAA\x11")
        self.assert_fails("Run: 3 matches in .text")

    def test_one_changed_byte_fails(self):
        changed = (FIRST[0], "DE AD ?? EE")
        self.use(table_text(changed, SECOND), map_text((changed[0], "0x1010", changed[1], "in file"), SECOND_ROW))
        self.assert_fails("First thing: no match")

    def test_the_hook_map_must_give_the_place_where_it_is_found(self):
        self.use(table_text(FIRST), map_text(("First thing", "0x1011", FIRST[1], "in file")))
        self.assert_fails("First thing: found at RVA 0x1010, the hook map says 0x1011")
        self.use(table_text(FIRST), map_text(("First thing", "unknown", FIRST[1], "in file")))
        self.assert_fails("the hook map says no RVA")

    def test_a_wildcard_matches_any_byte_but_only_one(self):
        data = b"\x01\x02\x03\x01\x09\x03\x01\x02\x04"
        self.assertEqual(signatures.find_all(data, signatures.parse_pattern("01 ?? 03")), [0, 3])

    def test_matches_at_both_ends_and_overlapping_ones_are_found(self):
        pattern = signatures.parse_pattern("AA ?? AA")
        self.assertEqual(signatures.find_all(b"\xAA\x00\xAA\x00\xAA", pattern), [0, 2])
        self.assertEqual(signatures.find_all(b"\x00\xAA\x01\xAA", pattern), [1])
        self.assertEqual(signatures.find_all(b"\xAA\x01", pattern), [])

    def test_the_search_agrees_with_a_plain_one_on_random_data(self):
        chance = random.Random(5)
        for _ in range(300):
            data = bytes(chance.choice(b"\x01\x02\x03") for _ in range(chance.randrange(0, 40)))
            pattern = [chance.choice([1, 2, 3, None]) for _ in range(chance.randrange(1, 5))]
            pattern[0], pattern[-1] = chance.choice([1, 2, 3]), chance.choice([1, 2, 3])
            plain = [at for at in range(len(data) - len(pattern) + 1)
                     if all(want is None or data[at + i] == want for i, want in enumerate(pattern))]
            self.assertEqual(signatures.find_all(data, pattern), plain, (data, pattern))

    # --- the code and the hook map ---

    def test_a_signature_missing_from_the_hook_map_fails(self):
        self.use(table_text(FIRST, SECOND), map_text(FIRST_ROW))
        self.assert_fails(f"Second thing: in {TABLE} but not in {MAP}")

    def test_a_row_the_code_does_not_use_yet_is_still_checked(self):
        self.use(table_text(FIRST), map_text(FIRST_ROW, SECOND_ROW))
        self.assertIn("2 match once in 9.9, 1 of them used by the mod", self.run_check())
        name, rva, _, status = SECOND_ROW
        self.use(table_text(FIRST), map_text(FIRST_ROW, (name, rva, "CA FE CA FE CA FE", status)))
        self.assert_fails("Second thing: no match")
        self.use(table_text(FIRST), map_text(FIRST_ROW, (name, rva, "CA ?", status)))
        self.assert_fails(f"Second thing: the signature in {MAP} is not valid")

    def test_a_lead_in_the_map_that_the_code_does_not_use_is_fine(self):
        self.use(table_text(FIRST), map_text(FIRST_ROW, ("Second thing", "?", "CA FE", "lead")))
        self.assertIn("1 match once", self.run_check())

    def test_the_code_cannot_use_a_lead(self):
        self.use(table_text(FIRST), map_text(("First thing", "0x1010", FIRST[1], "lead")))
        self.assert_fails(f"First thing: the code uses it, but {MAP} says 'lead'")
        self.use(table_text(FIRST), map_text(("First thing", "0x1010", FIRST[1], "probably")))
        self.assert_fails("says 'probably'")

    def test_different_bytes_in_the_code_and_the_map_fail(self):
        self.use(table_text(FIRST), map_text(("First thing", "0x1010", "DE AD ?? EF 00", "in file")))
        self.assert_fails("First thing: different signatures", "DE AD ?? EF 00", "DE AD ?? EF")

    def test_the_same_bytes_in_another_spelling_agree(self):
        self.use(table_text(("First thing", "de ad ?? ef")), map_text(FIRST_ROW))
        self.assertIn("1 match once", self.run_check())

    def test_a_renamed_signature_is_missing_from_the_map(self):
        self.use(table_text(("Other name", FIRST[1])), map_text(FIRST_ROW))
        self.assert_fails(f"Other name: in {TABLE} but not in {MAP}")

    def test_an_invalid_signature_in_the_map_fails(self):
        self.use(table_text(FIRST), map_text(("First thing", "0x1010", "DE AD ??", "in file")))
        self.assert_fails(f"First thing: the signature in {MAP} is not valid")

    def test_the_map_needs_its_columns_and_rows_of_five_cells(self):
        good = map_text(FIRST_ROW)
        (self.dir / MAP).write_text(good.replace("| RVA |", "| Address |"), encoding="utf-8")
        self.assert_fails("must have the columns")
        (self.dir / MAP).write_text("# Map\n", encoding="utf-8")
        self.assert_fails("no '## Signatures' table")
        (self.dir / MAP).write_text(good.replace("| in file | test |", "| in file |"), encoding="utf-8")
        self.assert_fails("4 cells")

    # --- the table in the code ---

    def test_stereo_preflight_is_separate_and_backed_by_the_hook_map(self):
        stereo = signatures.read_table(machine.ROOT / "src/decima/stereo.h")
        self.assertEqual(len(stereo), 44)
        startup = dict(signatures.read_table(machine.ROOT / TABLE))
        self.assertFalse(set(startup).intersection(dict(stereo)))
        for build in machine.game_record()["build"]:
            rows = signatures.read_map(machine.ROOT / build["hook_map"])
            self.assertEqual(signatures.disagreements(stereo, rows, build["hook_map"]), [])

    def test_the_table_of_this_repository_can_be_read(self):
        table = signatures.read_table(machine.ROOT / TABLE)
        self.assertEqual([name for name, _ in table], [
            "StreamingManager constructor", "gStreamingManager store",
            "DSCameraService SetEnableForceSubjectiveCameraMode, implementation",
            "DSCameraService IsForceSubjectiveCamera, implementation",
            "DSUISplashScreenMenuFunction update", "DSUISplashScreenMenuFunction OnFinishSIELogo",
            "DSUISplashScreenMenuFunction OnFinishDecimaLogo",
            "DSUISplashScreenMenuFunction title UI load", "DSUIRootMenuController update"])

    def test_the_table_must_be_plain_rows_with_valid_patterns(self):
        for text, expected in (
            ("// nothing here\n", "no kSignatures list"),
            (table_text(), "the list is empty"),
            (table_text(FIRST, ("First thing", "AA BB")), "First thing: the name is empty or used twice"),
            (table_text(("", "AA BB")), "(no name): the name is empty or used twice"),
            (table_text(("Wild", "?? AA")), "Wild: it must start and end with an exact byte"),
            (table_text(("Odd", "AA B")), "Odd: 'B' is not two hex digits"),
            (table_text(("Nothing", "")), "Nothing: '' is not two hex digits"),
            (table_text(FIRST).replace('"DE AD ?? EF"', '"DE AD " "?? EF"'), 'cannot read "'),
            (table_text(FIRST).replace("\n};", "    macro(),\n};"), 'cannot read "macro()'),
        ):
            with self.subTest(expected):
                (self.dir / TABLE).write_text(text, encoding="utf-8")
                self.assert_fails(expected)

    def test_comments_in_the_table_are_not_rows(self):
        text = table_text(FIRST, SECOND).replace("    {", '    // {"Gone", "AA BB"},\n    {', 1)
        text = text.replace("\n};", '\n    /* {"Also gone", "CC DD"} */\n};')
        (self.dir / TABLE).write_text(text, encoding="utf-8")
        self.assertIn("2 match once", self.run_check())

    def test_patterns_that_scan_h_refuses_are_refused_here_too(self):
        for text in ("", " ", "4", "489", "48 8", "48  89", " 48 89", "48 89 ", "48-89", "4G 89", "?", "???", "4? 89",
                     "0x48 0x89", "?? 48 89", "48 89 ??", "??", "?? ?? ??"):
            with self.subTest(text), self.assertRaises(ValueError):
                signatures.parse_pattern(text)
        self.assertEqual(signatures.parse_pattern("48 8b ?? 5C"), [0x48, 0x8B, None, 0x5C])

    # --- signatures outside the table: the running mod scans for the bytes in the code, never for the map's ---

    def write(self, text, file="src/decima/feature.h"):
        path = self.dir / file
        path.parent.mkdir(parents=True, exist_ok=True)
        path.write_text(text, encoding="utf-8")

    def test_a_shorter_pattern_in_the_code_than_in_the_map_fails(self):
        # The guard classifier: the map's bytes matched once, the code's shorter ones twice, and only the game noticed.
        self.use(table_text(FIRST), map_text(FIRST_ROW, SECOND_ROW), both_in()[:0x80] + bytes.fromhex("CAFEBABE") + bytes(0x7C))
        self.write('inline constexpr Signature kSecond{\n    "Second thing",\n    "CA FE BA BE"};\n')
        for settings in (None, {}):  # with the game, and without one
            with self.subTest(settings):
                self.assert_fails(f"src/decima/feature.h: Second thing: no row of {MAP} has these bytes", settings=settings)

    def test_a_signature_outside_the_table_may_have_its_own_name_but_not_its_own_bytes(self):
        self.use(table_text(FIRST), map_text(FIRST_ROW, SECOND_ROW))
        self.write('constexpr Signature kSecond{"What the code calls it", "ca fe BA"  // the rest follows\n   " BE 00"};\n')
        self.assertIn("2 match once in 9.9, 2 of them used by the mod", self.run_check())
        self.write('struct Row { const char *name, *bytes; } row{"Elsewhere", "CA FE BA BE 01"};\n', "src/ds2/other.cpp")
        self.assert_fails("src/ds2/other.cpp: Elsewhere: no row of", "CA FE BA BE 01")

    def test_a_signature_outside_the_table_cannot_be_a_lead(self):
        self.use(table_text(FIRST), map_text(FIRST_ROW, ("Second thing", "0x1050", SECOND[1], "lead")))
        self.write(f'constexpr Signature kSecond{{"Second thing", "{SECOND[1]}"}};\n')
        self.assert_fails(f"src/decima/feature.h: Second thing: the code uses it, but {MAP} says 'lead'")

    def test_a_signature_the_check_cannot_read_fails_instead_of_passing(self):
        self.use(table_text(FIRST), map_text(FIRST_ROW, SECOND_ROW))
        self.write('constexpr std::string_view kBytes = "CA FE BA BE 00";\n')
        self.assert_fails('src/decima/feature.h: cannot read the signature "CA FE BA BE 00')
        self.write('constexpr Signature kWild{"Second thing", "CA FE BA BE ??"};\n')
        self.assert_fails("src/decima/feature.h: Second thing: it must start and end with an exact byte")

    def test_every_signature_of_this_repository_is_in_the_hook_map(self):
        written = signatures.read_code(machine.ROOT)
        self.assertGreater(len(written), 150)
        self.assertIn("Player incoming attack guard classification", [name for _, name, _ in written])
        for build in machine.game_record()["build"]:
            rows = signatures.read_map(machine.ROOT / build["hook_map"])
            self.assertEqual(signatures.unmapped(written, rows, build["hook_map"]), [])

    # --- no game, an unknown game, a damaged game ---

    def test_without_a_game_it_says_so_and_still_compares_the_code_and_the_map(self):
        for settings in ({}, {"game_dir": str(self.dir / "nowhere")}, {"lab_dir": str(self.dir / "nowhere")}):
            with self.subTest(settings):
                self.assertRegex(self.run_check(settings), r"^\[  --\] signatures: skipped, no DS2.exe found .*agree")
        self.use(table_text(FIRST, SECOND), map_text(FIRST_ROW))
        self.assert_fails(f"Second thing: in {TABLE} but not in {MAP}", settings={})

    def test_an_unknown_build_is_skipped_in_plain_sight(self):
        (self.dir / "game" / "DS2.exe").write_bytes(fake_exe(b"another build"))
        line = self.run_check()
        self.assertRegex(line, r"^\[  --\] signatures: skipped, .*DS2\.exe is not a build listed in game\.toml")
        self.assertNotIn("match once", line)

    def test_the_copy_in_the_lab_comes_first_and_an_unknown_one_is_passed_over(self):
        lab = self.dir / "lab" / "binaries" / "9.9"
        lab.mkdir(parents=True)
        settings = {"lab_dir": str(self.dir / "lab"), "game_dir": str(self.dir / "game")}
        known = (self.dir / "game" / "DS2.exe").read_bytes()
        (lab / "DS2.exe").write_bytes(known)
        (self.dir / "game" / "DS2.exe").write_bytes(fake_exe(b"changed by an update"))
        self.assertIn("2 match once in 9.9", self.run_check(settings))
        (lab / "DS2.exe").write_bytes(fake_exe(b"an old copy"))
        (self.dir / "game" / "DS2.exe").write_bytes(known)
        self.assertIn("2 match once in 9.9", self.run_check(settings))

    def test_the_copy_in_the_lab_is_read_before_the_game(self):
        lab = self.dir / "lab" / "binaries" / "9.9"
        lab.mkdir(parents=True)
        (lab / "DS2.exe").write_bytes((self.dir / "game" / "DS2.exe").read_bytes())
        seen = []

        def identify(path, record):
            seen.append(path)
            return machine.identify_exe(path, record)

        settings = {"lab_dir": str(self.dir / "lab"), "game_dir": str(self.dir / "game")}
        found = signatures.find_executable(self.record, settings, identify)
        self.assertEqual(found, (lab / "DS2.exe", "9.9", ""))
        self.assertEqual(seen, [lab / "DS2.exe"])

    def test_an_executable_that_is_not_a_good_64_bit_pe_fails_instead_of_passing(self):
        text = b"\x11" * 0x20
        good = fake_exe(text)
        for what, content in (("cut inside the headers", good[:0x100]), ("cut inside .text", good[:0x210]),
                              ("32-bit", fake_exe(text, machine=0x14C)), ("PE32", fake_exe(text, magic=0x10B)),
                              ("no .text", fake_exe(text, section=b".code")), ("not a PE", b"MZ" + bytes(0x400)),
                              ("pointing outside", good[:0x3C] + b"\xFF\xFF\xFF\x7F" + good[0x40:])):
            with self.subTest(what):
                self.install(self.dir / "game", content)
                self.assert_fails("DS2.exe:")

    def test_a_missing_hook_map_is_reported_by_name(self):
        (self.dir / MAP).unlink()
        self.assert_fails("cannot read", MAP)


if __name__ == "__main__":
    unittest.main()
