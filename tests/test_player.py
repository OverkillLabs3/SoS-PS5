"""The Linux launcher's settings reach the game as they do on Windows."""

import tempfile
import unittest
from pathlib import Path

from tools.sos_linux import player, settings


class PlayerTest(unittest.TestCase):
    def setUp(self):
        folder = tempfile.TemporaryDirectory()
        self.addCleanup(folder.cleanup)
        self.root = Path(folder.name)

    def ini(self, text):
        (self.root / player.INI_NAME).write_text(text, encoding="utf-8")
        return player.read_ini(self.root)

    def test_defaults_without_a_settings_file(self):
        self.assertEqual(player.environment(player.read_ini(self.root)), {"SOS_START_BORDERLESS": "0"})

    def test_a_damaged_settings_file_gives_the_defaults(self):
        self.assertEqual(player.environment(self.ini("no section\n[display\n")), {"SOS_START_BORDERLESS": "0"})

    def test_every_option(self):
        ini = self.ini("[display]\nframe_rate=120\nmode=borderless\n[startup]\nskip_intro=1\n"
                       "[quality_of_life]\nskip_dialogue=1\nreveal_full_map=1\nshow_in_game_fps=1\n")
        self.assertEqual(player.environment(ini), {
            "SOS_START_BORDERLESS": "1", "SOS_SKIP_INTRO": "1", "SOS_SKIP_DIALOGUE": "1", "SOS_REVEAL_FULL_MAP": "1",
            "SOS_SHOW_IN_GAME_FPS": "1", "APS5_VBLANK_HZ": "1000", "APS5_PRESENT_UNCAPPED": "1", "APS5_FPS_CAP": "120"})

    def test_unlocked_has_no_cap_and_options_can_be_off(self):
        ini = self.ini("[display]\nframe_rate=unlocked\nmode=windowed\n[startup]\nskip_intro=0\n")
        self.assertEqual(player.environment(ini), {
            "SOS_START_BORDERLESS": "0", "APS5_VBLANK_HZ": "1000", "APS5_PRESENT_UNCAPPED": "1"})

    def test_game_folder_is_the_first_line(self):
        self.assertIsNone(player.game_folder(self.root))
        (self.root / player.FOLDER_NAME).write_text("/games/Sons of Sparta \n", encoding="utf-8")
        self.assertEqual(player.game_folder(self.root), Path("/games/Sons of Sparta"))

    def test_resolution_reaches_the_game_and_its_output(self):
        settings.ensure_seed(self.root)
        (self.root / "prep").mkdir()
        media = self.root / "app0" / "Media"
        media.mkdir(parents=True)
        (media / "boot.config").write_text("a-video-out-width=1920\nb-video-out-width=1920\nother=1920\n")
        for lines, index, width in (("1440", 6, "2560"), ("2160", 0, "3840"), ("1080", 8, None)):
            player.apply_resolution(self.root, self.ini(f"[display]\nresolution={lines}\n"))
            self.assertEqual(settings.read_int(self.root, "resolutionIndex"), index)
            alias = player.boot_config_alias(self.root)
            if width is None:
                self.assertEqual(alias, "")
                continue
            name, _, file = alias.partition("|")
            self.assertEqual(name, "app0/Media/boot.config")
            self.assertEqual(Path(file).read_text(), f"a-video-out-width={width}\nb-video-out-width={width}\nother=1920\n")

    def test_the_games_own_resolution_stays(self):
        settings.ensure_seed(self.root)
        settings.write_int(self.root, "resolutionIndex", 6)
        player.apply_resolution(self.root, self.ini("[display]\nmode=windowed\n"))
        self.assertEqual(settings.read_int(self.root, "resolutionIndex"), 6)


if __name__ == "__main__":
    unittest.main()
