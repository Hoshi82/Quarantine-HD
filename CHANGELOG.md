# Quarantine HD 0.3.0

First Windows x64 release of the HD fork, based on Second Save 0.2.0. Requires the English DOS CD.

- Added HD world rendering up to 2160p, depth testing and optional frame interpolation.
- Separated presentation from game timing and added VSync, frame caps and an FPS counter.
- Added F12 options, the driving minimap, quicksave, quickload and CD track controls.
- Updated input handling, passenger displays, vehicle drawing and shutdown.

---

# Changelog

## 0.2.0

- **The French CD version is supported** (#4). The same program now runs either the English or the French
  disc: the launcher recognises which one you have ("Quarantine French CD found") and runs the code
  translated from that disc's executable. The French version keeps its own installed files and saved games
  (`data-fr/` and `save-fr/` in the user folder), so English saves are left alone.

## 0.1.1

- **Fixed: the game froze on the GameTek/title screen** on Windows and Linux (Steam Deck included) and
  only moved while the window was being dragged or alt-tabbed (#1). Waiting for the screen's vsync on a
  60 Hz display took longer than a 70 Hz frame, so the game itself got no time to run. The picture is now
  presented without waiting for vsync (the game is still limited to 70 Hz), and a slow present can no
  longer starve the game. This also gives the game more time on every system, which may help with menu
  input and screens that appeared incomplete (#2).
- The project's own code is now under the MIT license (#5).

## 0.1.0 — first release

The whole game runs natively: the DOS executable is translated to C, with no emulator.

- **Launcher**: pick your disc image (.cue/.bin, .nrg or .iso, or drag it onto the window); it checks the
  disc is the right version, installs the game's files on first start, and plays the CD music straight
  from the image. Works with mouse, keyboard and controller.
- **Settings**: window or fullscreen (F11), picture filters (Sharp, Smooth, Crisp, CRT, Scale4x; F10),
  4:3 or square pixels, music and effects volume, 70 Hz frame limit, optional copy-protection screen.
- **Sound**: sound effects and CD music.
- **Controllers**: Xbox, PlayStation, Switch Pro and other SDL-supported pads, with menu and driving layouts.
- **Low CPU use**: the game's busy-waits sleep instead of spinning.
- **Platforms**: Windows x64, macOS 11+ (universal), Linux x86-64.

Known limitations:
- Only the version of the game whose `SKIPIT.EXE` is 572,501 bytes is supported.
- The Windows and Linux builds have been checked by automated runs (Wine, a container), not yet by players
  on real machines; the macOS build's Intel half hasn't been run. Reports welcome.
- No analog steering: the stick acts like the arrow keys, as in the original.
