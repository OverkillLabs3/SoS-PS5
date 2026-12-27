import sys
import tempfile
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "tools"))

from sos_linux import prefs  # noqa: E402


class LauncherChoicesTest(unittest.TestCase):
    def choices(self, text):
        ini = Path(tempfile.mkdtemp()) / "launcher.ini"
        if text is not None:
            ini.write_text(text)
        return prefs.launcher_choices(ini)

    def test_missing_file_changes_nothing(self):
        self.assertEqual(self.choices(None), ({"SOS_START_BORDERLESS": "0"}, None))

    def test_every_setting(self):
        env, resolution = self.choices(
            "[display]\nmode=borderless\nresolution=1080\nframe_rate=120\n[startup]\nskip_intro=1\n"
            "[quality_of_life]\nskip_dialogue=1\nreveal_full_map=1\nshow_in_game_fps=1\n"
        )
        self.assertEqual(resolution, 8)
        self.assertEqual(
            env,
            {"SOS_START_BORDERLESS": "1", "SOS_SKIP_INTRO": "1", "SOS_SKIP_DIALOGUE": "1", "SOS_REVEAL_FULL_MAP": "1", "SOS_SHOW_IN_GAME_FPS": "1",
             "APS5_VBLANK_HZ": "1000", "APS5_PRESENT_UNCAPPED": "1", "APS5_FPS_CAP": "120"},
        )

    def test_unlocked_has_no_cap_and_off_is_off(self):
        env, resolution = self.choices("[display]\nmode=windowed\nresolution=2160\nframe_rate=unlocked\n[startup]\nskip_intro=0\n")
        self.assertEqual(resolution, 0)
        self.assertNotIn("APS5_FPS_CAP", env)
        self.assertNotIn("SOS_SKIP_INTRO", env)
        self.assertEqual(env["APS5_PRESENT_UNCAPPED"], "1")


if __name__ == "__main__":
    unittest.main()
