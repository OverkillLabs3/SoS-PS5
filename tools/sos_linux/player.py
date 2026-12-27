"""Starts the game for the Linux launcher: game folder, preparation and the settings in launcher.ini.

The same choices as the Windows launcher makes (launcher/launcher.cpp), with everything in one folder:
launcher.ini, game-folder.txt (the player's own game files), prepared/ (program, saves, shader cache) and logs/.
"""

from __future__ import annotations

import configparser
from pathlib import Path

from . import settings

INI_NAME, FOLDER_NAME, PREPARED_NAME = "launcher.ini", "game-folder.txt", "prepared"
RESOLUTION_INDEX = {"2160": 0, "1440": 6, "1080": 8}
OUTPUT_WIDTH = {0: "3840", 6: "2560"}
BOOT_CONFIG = "app0/Media/boot.config"
BOOT_WIDTH = "video-out-width="


def game_folder(root: Path) -> Path | None:
    """The first line of game-folder.txt, as the launcher writes it."""
    try:
        lines = (root / FOLDER_NAME).read_text(encoding="utf-8").splitlines()
    except OSError:
        return None
    text = lines[0].strip() if lines else ""
    return Path(text) if text else None


def read_ini(root: Path) -> configparser.ConfigParser:
    parser = configparser.ConfigParser(interpolation=None, strict=False)
    try:
        parser.read(root / INI_NAME, encoding="utf-8")
    except (configparser.Error, UnicodeDecodeError):
        return configparser.ConfigParser()
    return parser


def environment(ini: configparser.ConfigParser) -> dict[str, str]:
    """What the runtime reads for these settings; an option that is off is left out or 0."""
    def on(section: str, key: str) -> bool:
        return ini.get(section, key, fallback="0").strip() == "1"

    env = {"SOS_START_BORDERLESS": "1" if ini.get("display", "mode", fallback="").strip() == "borderless" else "0"}
    for section, key, variable in (("startup", "skip_intro", "SOS_SKIP_INTRO"),
                                   ("quality_of_life", "skip_dialogue", "SOS_SKIP_DIALOGUE"),
                                   ("quality_of_life", "reveal_full_map", "SOS_REVEAL_FULL_MAP"),
                                   ("quality_of_life", "show_in_game_fps", "SOS_SHOW_IN_GAME_FPS")):
        if on(section, key):
            env[variable] = "1"
    rate = ini.get("display", "frame_rate", fallback="60").strip()
    if rate in ("120", "unlocked"):
        env.update(APS5_VBLANK_HZ="1000", APS5_PRESENT_UNCAPPED="1")
        if rate == "120":
            env["APS5_FPS_CAP"] = "120"
    return env


def apply_resolution(prepared: Path, ini: configparser.ConfigParser) -> None:
    """Store the chosen resolution in the game's own settings, which is where the game keeps it."""
    index = RESOLUTION_INDEX.get(ini.get("display", "resolution", fallback="").strip())
    if index is not None:
        settings.write_int(prepared, "resolutionIndex", index)


def boot_config_alias(prepared: Path) -> str:
    """At 1440p and 4K the engine also needs a wider output than the 1920 in the game's boot.config."""
    width = OUTPUT_WIDTH.get(settings.read_int(prepared, "resolutionIndex"))
    if width is None:
        return ""
    try:
        text = (prepared / BOOT_CONFIG).read_bytes().decode("latin-1")
    except OSError:
        return ""
    if BOOT_WIDTH + "1920" not in text:
        return ""
    target = prepared / "prep" / "boot.config"
    target.write_bytes(text.replace(BOOT_WIDTH + "1920", BOOT_WIDTH + width).encode("latin-1"))
    return f"{BOOT_CONFIG}|{target}"
