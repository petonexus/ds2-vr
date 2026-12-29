"""Every limit is broken on purpose here: a limit that cannot fail protects nothing."""
import sys
import tempfile
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
import limits

SIGNATURE = '"48 89 05 ?? ?? ?? ?? E8 ?? ?? ?? ??"'


class Limits(unittest.TestCase):
    def setUp(self):
        folder = tempfile.TemporaryDirectory()
        self.addCleanup(folder.cleanup)
        self.root = Path(folder.name)

    def errors(self, files):
        for name, content in files.items():
            path = self.root / name
            path.parent.mkdir(parents=True, exist_ok=True)
            path.write_bytes(content if isinstance(content, bytes) else content.encode())
        return limits.check(self.root, sorted(files))

    def assert_broken(self, files, *expected):
        errors = self.errors(files)
        self.assertEqual(len(errors), 1, errors)
        for text in expected:
            self.assertIn(text, errors[0])

    def test_a_clean_project_passes(self):
        self.assertEqual(self.errors({
            "AGENTS.md": "short",
            "src/README.md": f"prose may show {SIGNATURE}",
            "src/core/pose.h": "#include <cmath>\nfloat table[] = {10, 20, 30};\n",
            "src/core/eyes.cpp": '#include "core/pose.h"\n#include "pose.h"\n',
            "src/xr/session.cpp": '#include "core/pose.h"\n#include <openxr/openxr.h>\n',
            "src/decima/signatures.h": f"constexpr auto kStore = {SIGNATURE};\nauto base = 0x140000000;\n",
        }), [])

    def test_a_lower_layer_cannot_include_a_higher_one(self):
        self.assert_broken({"src/ds2/hands.h": "", "src/render/eye.cpp": '#include "ds2/hands.h"\n'},
                           "src/render/eye.cpp:1", "render must not include ds2")

    def test_a_relative_path_does_not_get_around_the_layers(self):
        self.assert_broken({"src/decima/camera.h": "", "src/xr/a.cpp": '\n#include "../decima/camera.h"\n'},
                           "src/xr/a.cpp:2", "xr must not include decima")

    def test_core_cannot_include_the_platform(self):
        for header in ("<windows.h>", "<openxr/openxr.h>", "<d3d12.h>", '"minhook.h"'):
            with self.subTest(header):
                self.assert_broken({"src/core/a.cpp": f"#include {header}\n"}, "core may include only itself")

    def test_core_cannot_include_another_layer(self):
        self.assert_broken({"src/xr/session.h": "", "src/core/a.cpp": '#include "xr/session.h"\n'},
                           "core must not include xr")

    def test_a_folder_that_is_not_a_layer(self):
        self.assert_broken({"src/utils/a.h": ""}, "src/utils is not a layer")

    def test_signatures_and_addresses_stay_in_decima(self):
        for code in (SIGNATURE, '"\\x48\\x89\\x05\\xE8\\x33\\xD2"', "0x48, 0x89, 0x05, 0xE8, 0x33, 0xD2, 0x41, 0xB8",
                     "0x1426D9000"):
            with self.subTest(code):
                self.assert_broken({"src/ds2/a.cpp": f"auto x = {code};\n"}, "src/ds2/a.cpp:1", "belong in src/decima")

    def test_long_files(self):
        self.assert_broken({"tools/a.py": "pass\n" * (limits.MAX_CODE_LINES + 1)}, "801 lines")
        self.assertEqual(self.errors({"tools/a.py": "pass\n" * limits.MAX_CODE_LINES}), [])

    def test_large_files(self):
        self.assert_broken({"docs/picture.png": b"\0" * (limits.MAX_FILE_BYTES + 1)}, "1,048,577 bytes")

    def test_agent_rules_stay_short(self):
        self.assert_broken({"AGENTS.md": "x" * (limits.MAX_AGENTS_BYTES + 1)}, "AGENTS.md", "4,097 bytes")

    def test_game_files_and_binaries(self):
        for name in ("DS2.exe", "version.dll", "save/manualsave0.dat", "ghidra/ds2.gpr"):
            with self.subTest(name):
                self.assert_broken({name: b"x"}, name, "do not belong")

    def test_a_renamed_executable_is_still_found(self):
        self.assert_broken({"docs/notes.txt": b"MZ\x90\x00"}, "docs/notes.txt", "do not belong")


if __name__ == "__main__":
    unittest.main()
