"""launcher.json for the Mac app, made from launcher/shell/game.json: python3 launcher_json.py <game.json> <version>

The launcher and its pages are those of Windows and Linux. Different here: the game folder is chosen and stays where it is,
and settings nothing reads on macOS are left out.
"""

import json
import sys

UNUSED = {"icons"}  # the button pictures are made by the Windows launcher

with open(sys.argv[1], encoding="utf-8") as handle:
    game = json.load(handle)

game["Version"] = sys.argv[2]
game["PosixRenderer"] = "Vulkan 1.3 / MoltenVK, Rosetta 2"
game["PosixArguments"] = []
game["PosixFiles"] = {
    "Label": "Your own game folder, it is not changed",
    "PathFile": "game-folder",
    "Required": ["eboot.bin|eboot.elf", "sce_sys", "sce_module", "Media"],
    "Help": "Choose the folder with your own decrypted game files.",
}
game["Quick"] = [name for name in game["Quick"] if name not in UNUSED]
for page in game["Pages"]:
    for card in page["Cards"]:
        card["Settings"] = [setting for setting in card["Settings"] if setting["Id"] not in UNUSED]
        for setting in card["Settings"]:
            if setting["Id"] == "fps":
                card["PosixNote"] = "F12 shows the performance overlay in the game."
json.dump(game, sys.stdout, ensure_ascii=False, indent=1)
