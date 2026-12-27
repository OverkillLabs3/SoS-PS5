Sons of Sparta for macOS (Apple silicon, first test version)

You need your own decrypted copy of the game: a folder with eboot.bin, Media, sce_module and sce_sys. No game files are
included, and your folder is never changed. Tested with PPSA28997, version 01.008.001.

Install
1. Drag "Sons of Sparta" onto Applications.
2. The app is not notarized by Apple, so macOS blocks it the first time: double click it, press Done, then
   System Settings > Privacy & Security > Open Anyway.
3. It needs Rosetta 2 and Apple's Command Line Tools. If one is missing, the app says so. In Terminal:
       softwareupdate --install-rosetta
       xcode-select --install

Play
- Open the app, choose your game folder in the launcher (Browse) and press Play. The first start prepares the game, which
  takes a moment, and needs about 1 GB of space. The game uses files from your folder while it runs, so leave the folder
  where it is.
- Settings in the launcher: frame rate (60, 120, unlocked), resolution, window or borderless full screen, performance
  overlay, skip intro, skip dialogue (Cross skips the line), reveal the full map, check for new versions.
- Keys: Enter = Cross, C = Circle, left click = Square, I = Triangle, W A S D = left stick, arrow keys = D-pad,
  Esc = Options, F11 = full screen, F12 = performance overlay.
- Everything is in ~/Library/Application Support/SonsOfSparta-PS5: launcher.ini, game-folder, logs/last-run.log, and in
  prepared the prepared game with its logs and your saves (_sd).

Limits
- On a MacBook Air M1 at 1920 x 1080 the first boss fight runs at about 60 frames per second. New scenes stutter for a
  moment while their shaders are built for the first time.
- Not on the Mac: HDR, the choice of button icons and the in-game cheat menu.
- Only the beginning of the game was tested.
