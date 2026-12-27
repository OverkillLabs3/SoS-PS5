"""Host preferences, stored the way the Windows launcher stores them."""

from __future__ import annotations

import configparser
from pathlib import Path

MODES = ("Windowed", "Borderless")
FILE_NAME = "launcher.ini"


def _read(prepared: Path) -> configparser.ConfigParser:
    parser = configparser.ConfigParser()
    path = prepared / FILE_NAME
    if path.exists():
        parser.read(path, encoding="utf-8")
    return parser


def display_mode(prepared: Path) -> str:
    return _read(prepared).get("Display", "Mode", fallback=MODES[0])


def set_display_mode(prepared: Path, mode: str) -> None:
    if mode not in MODES:
        raise ValueError(f"unknown display mode {mode}")
    parser = _read(prepared)
    if not parser.has_section("Display"):
        parser.add_section("Display")
    parser.set("Display", "Mode", mode)
    with (prepared / FILE_NAME).open("w", encoding="utf-8") as handle:
        parser.write(handle)


# resolutionIndex of the heights the graphical launcher offers.
RESOLUTION_INDEX = {"2160": 0, "1440": 6, "1080": 8}


def launcher_choices(ini: Path) -> tuple[dict[str, str], int | None]:
    """What launcher.ini of the graphical launcher asks for: environment for the game and a resolutionIndex, if chosen.

    The variables are those the Windows launcher sets (launcher.cpp).
    """
    parser = configparser.ConfigParser(interpolation=None)
    if ini.exists():
        parser.read(ini, encoding="utf-8")

    def value(section: str, key: str) -> str:
        return parser.get(section, key, fallback="").strip().lower()

    env = {"SOS_START_BORDERLESS": "1" if value("display", "mode") == "borderless" else "0"}
    for section, key, variable in (
        ("startup", "skip_intro", "SOS_SKIP_INTRO"),
        ("quality_of_life", "skip_dialogue", "SOS_SKIP_DIALOGUE"),
        ("quality_of_life", "reveal_full_map", "SOS_REVEAL_FULL_MAP"),
        ("quality_of_life", "show_in_game_fps", "SOS_SHOW_IN_GAME_FPS"),
    ):
        if value(section, key) == "1":
            env[variable] = "1"
    rate = value("display", "frame_rate")
    if rate in ("120", "unlocked"):
        env["APS5_VBLANK_HZ"] = "1000"
        env["APS5_PRESENT_UNCAPPED"] = "1"
        if rate == "120":
            env["APS5_FPS_CAP"] = "120"
    return env, RESOLUTION_INDEX.get(value("display", "resolution"))
