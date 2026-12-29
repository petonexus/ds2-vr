import sys
import tempfile
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
from commands import mutate


class Delivery(unittest.TestCase):
    def test_review_roots(self):
        for name in ["src/loader/new.cpp", "src/decima/a.h", "tools/commands/install.py", "tools/saves.py",
                     "tools/guard.py", "tools/runner.py", "tools/install.py", "tools/owner.py", "tools/session.py"]:
            self.assertTrue(mutate.sensitive(name), name)
        self.assertFalse(mutate.sensitive("src/core/a.h"))

    def test_changed_lines_not_context_or_deleted_lines(self):
        text = "@@ -2 +2,2 @@ test\n-old\n+one\n+two\n@@ -5 +6,0 @@\n-drop\n@@ -9 +10 @@\n-a\n+b"
        self.assertEqual(list(mutate.changed(text)), [2, 3, 10])
        self.assertEqual(mutate.flip("    if (size >= 1) return true;"), "    if (size < 1) return true;")
        self.assertIsNone(mutate.flip("    // if (size >= 1) return true;"))

    def test_each_mutation_is_alone_and_only_sensitive_survivors_block(self):
        with tempfile.TemporaryDirectory() as folder:
            root = Path(folder)
            for path in ("tools/guard.py", "tools/test.py"):
                file = root / path
                file.parent.mkdir(exist_ok=True)
                file.write_text("a = True\nb = False\n")
                seen = []

                def test():
                    seen.append(file.read_text())
                    return "survived"

                blocked = mutate.trial(root, {path: [1, 2]}, test)
                self.assertEqual(blocked, path == "tools/guard.py")
                self.assertEqual(seen, ["a = False\nb = False\n", "a = True\nb = True\n"])
                self.assertEqual(file.read_text(), "a = True\nb = False\n")
