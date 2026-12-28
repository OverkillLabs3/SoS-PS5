Sons of Sparta for macOS (Apple silicon, EXPERIMENTAL)

Tested on one MacBook Air M1 only. Crashes, wrong graphics and low frame rates are possible, and other Macs may not work
at all.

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
- Keys: Enter or Space = Cross, C = Circle, left click = Square, I = Triangle, Q = L1, E = R1, R = L2, right click = R2,
  Shift = L3, Ctrl = R3, W A S D = left stick, F H T G = right stick, arrow keys = D-pad, Tab = map, Esc = Options,
  F11 = full screen, F12 = performance overlay, Cmd+Q = quit. Also Alt (Option) = R1, Backspace (Delete) = left half of the
  touchpad, mouse wheel = D-pad up and down, first side button = L2, middle click = mouse control on or off.
- DLC (optional): press Play once, then copy the unpacked folder of your own add-on into
  ~/Library/Application Support/SonsOfSparta-PS5/prepared/dlc (make the folder dlc). The game finds it on the next start.
- Everything is in ~/Library/Application Support/SonsOfSparta-PS5: launcher.ini, game-folder, logs/last-run.log, and in
  prepared the prepared game with its logs and your saves (_sd).

Limits
- On a MacBook Air M1 at 1920 x 1080 the first boss fight runs at about 60 frames per second. New scenes stutter for a
  moment while their shaders are built for the first time.
- Not on the Mac: HDR, the choice of button icons and the in-game cheat menu.
- Only the beginning of the game was tested.
