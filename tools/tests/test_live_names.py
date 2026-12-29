"""The numbers that `game set NAME` changes: one name that two parts of the mod read for different things turns both at once."""
import collections
import re
import unittest
from pathlib import Path

SOURCE = Path(__file__).resolve().parents[2] / "src"
# Read by two parts for the same thing: both halves of one gesture.
SHARED = {"ladder.top"}


class LiveNames(unittest.TestCase):
    def test_a_name_that_is_read_twice_is_meant_to_be(self):
        found = collections.Counter(name for path in SOURCE.rglob("*") if path.suffix in (".cpp", ".h", ".inl")
                                    for name in re.findall(r'\bvalue\("([\w.]+)"', path.read_text(encoding="utf-8")))
        self.assertGreater(len(found), 20, "the names are read as this test expects")
        self.assertEqual({name for name, times in found.items() if times > 1} - SHARED, set())


if __name__ == "__main__":
    unittest.main()
