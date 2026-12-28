import sys
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "tools"))

from sos_linux import relink  # noqa: E402


class Command(unittest.TestCase):
    def test_the_game_runs_on_intel_too(self):
        argv = relink.command(Path("relinker"), Path("eboot.elf"), Path("app.elf"))
        self.assertIn("--to-intel", argv)
        self.assertEqual(argv[-2:], ["eboot.elf", "app.elf"])


if __name__ == "__main__":
    unittest.main()
