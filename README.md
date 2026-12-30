# Quarantine HD

**Windows x64 · Version 0.3.0 · Requires your own English DOS CD**

[Download Quarantine HD 0.3.0 for Windows](https://github.com/Hoshi82/Quarantine-HD/releases/download/v0.3.0/Quarantine-HD-0.3.0-Windows-x64.zip) · [Release notes](https://github.com/Hoshi82/Quarantine-HD/releases/tag/v0.3.0) · [Controls](#controls) · [Build from source](#build-from-source)

Drive the streets of Kemo City with a higher-resolution 3D view, a live minimap and quicksaves. Quarantine HD is an unofficial fork of [Second Save’s native recompilation](https://github.com/second-save/quarantine-recomp) of *Quarantine* (1994). The HD renderer redraws the world at your chosen resolution while keeping the original cockpit, sprites, textures and menus. You can switch back to the original view during play.

![Driving through Kemo City with the minimap and optional FPS counter in the upper left](docs/driving.png)

## Install and play

1. Download the **Windows x64 ZIP** above. GitHub’s automatic source archives are for developers.
2. Extract the whole ZIP into a new folder. Keep **SDL3.dll** beside **Quarantine-HD.exe**.
3. Run **Quarantine-HD.exe**. Drag your disc image onto the launcher or select it with the disc image control. For CUE/BIN, select the **.cue** file.
4. Choose **Start game**. The first launch installs the game data in your user folder. Keep the image accessible for disc detection and CD music.
5. Press **F12** during play to change settings. Hold **Shift** while starting the EXE to reopen a skipped launcher.

No DOS emulator, compiler or Python installation is needed to play the Windows release.

### Which disc works?

| Edition or format | Support in Quarantine HD 0.3.0 |
| --- | --- |
| English DOS CD, SKIPIT.EXE of 572,501 bytes | Supported. The program checks the executable against the known English version. |
| French DOS CD, SKIPIT.EXE of 576,505 bytes | Use [Second Save v0.2.0](https://github.com/second-save/quarantine-recomp/releases/tag/v0.2.0). The HD renderer and save hooks currently target English game addresses. |
| CUE + BIN | Tested with the English CD. Keep every referenced BIN beside the CUE for CD audio. |
| Nero NRG | Supported by the disc reader. Music requires audio tracks in the image. |
| ISO | Data only. Standard ISO images have no CD audio tracks. |

Other editions are unverified. If the launcher rejects an image, check its edition and make sure all track files are present.

## F12 options

![F12 options with the frame rate, VSync, interpolation, minimap and sound settings](docs/options.png)

Use the mouse or arrow keys. **Esc** or **F12** resumes play. Changes are saved automatically.

- **Resolution** offers heights of 720, 800, 960, 1080, 1200, 1440, 1620, 1800 and 2160 pixels. At 2160p choose 2880 × 2160 for 4:3 or 3456 × 2160 for square pixels. Side bars preserve the original field of view.
- **High refresh rates** work best with HD, Sharp and an FPS limit matching your display. Try 144 or 240 with frame interpolation enabled. VSync can limit the output. The simulation still targets 70 steps per second.
- **Frame interpolation** estimates intermediate driving views. It requires HD and a limit above 70 or Unlimited. The cockpit and menus retain their original timing. Fast turns and newly visible surfaces can show artifacts. Turn it off to reduce visual latency.
- **FPS counter** shows new game and interpolated frames as FPS. OUT includes repeated presentations. Neither measures the physical monitor refresh rate. To compare, drive the same route with interpolation on and off.
- **Filters** include Sharp, Smooth, Crisp, CRT and Scale4x. Scale4x uses the original DOS image. If performance drops, lower the resolution or select Sharp.

## Controls

| Key | Action |
| --- | --- |
| F12 | Pause and open or close HD options |
| F6 / F9 | Quicksave / quickload during gameplay |
| F7 / F8 | Previous / next CD track from the beginning |
| F10 / Shift + F10 | Cycle filters / switch HD and original rendering |
| F11 | Toggle fullscreen |
| Insert | Show or hide the translucent minimap |
| Home / Page Up | Cycle map size / zoom through 1×, 2× and 3× |
| Arrow keys | Steer, accelerate, brake or reverse |
| Ctrl / Alt | Fire / cycle weapons |
| Tab / Space | Nitro / special item |
| Enter / M | Horn / original map |
| F1–F3 / Esc | Camera views / original game menu |

In the weapons shop **F6** still selects Standard. Use Left and Right to browse available items. In the repair shop select Repair and press Enter before changing the amount.

**Gamepad** support uses SDL3. Steer with the left stick or D-pad and use RT / LT for acceleration and braking. A fires, B activates nitro, X cycles weapons and Y uses a special item. Start opens the game menu and Back opens the map. In original menus use the D-pad, A and B.

### Reading the minimap

North stays at the top. The yellow arrow marks your taxi. Blue wrenches identify repair shops and red pistols mark weapon shops. A white dot marks a known entrance. Without a dot the marker identifies the map cell. A green diamond marks the passenger destination. When it leaves the map, the green edge arrow points directly toward it.

### Saves, settings and troubleshooting

Open **%APPDATA%\quarantine-recomp\Quarantine** in Windows Explorer. Settings are in **config-hd.ini**, installed files in **data** and saves in **save**. Earlier English builds can share these saves. Back up the save folder before upgrading.

- F6 replaces **QUICK.QSV**. Keep long-term checkpoints in the original Save Game slots. After loading, press a key at GAME PAUSED.
- If music is silent, check CD music and Music volume in F12 and verify that the image contains audio tracks. Music continues during passenger conversations.
- Some objects can still pop into view or clip. Later districts and full campaign progression have not been comprehensively tested.

## Build from source

The tested Windows build uses Python 3.12 with Capstone 5.0.6, LLVM-MinGW 20250613 (UCRT x86_64) and the [SDL3 MinGW development package 3.4.20](https://github.com/libsdl-org/SDL/releases/tag/release-3.4.20). From a clean checkout, supply the English executable from your own disc and the two unpacked tool directories.

~~~powershell
python -m pip install capstone==5.0.6
python release/windows.py "D:\SKIPIT.EXE" "C:\Tools\llvm-mingw-20250613-ucrt-x86_64" "C:\Tools\SDL3-3.4.20"
~~~

The script generates C files locally in **gen**, applies the English HD hooks and creates the Windows ZIP in **dist**. Keep generated files and game data out of commits. The inherited Linux and macOS packaging scripts have not been validated for this HD fork.

## Credits, licenses and rights

Quarantine HD is maintained by [Hoshi82](https://github.com/Hoshi82). Thanks to [Second Save](https://github.com/second-save/quarantine-recomp) for the static recompiler, native runtime and original port. See the [changelog](CHANGELOG.md) for this fork’s changes.

- The project’s own tools, runtime, build files and documentation are provided under the [MIT license](LICENSE). Copyright © 2026 Second Save. Retain the copyright and permission notices when redistributing covered material.
- [SDL3](https://github.com/libsdl-org/SDL) is distributed under the [zlib license](release/SDL-LICENSE.txt). Both license files accompany the Windows build. [Capstone](https://github.com/capstone-engine/capstone) and [LLVM-MinGW](https://github.com/mstorsjo/llvm-mingw) are build dependencies.
- *Quarantine*, its program code, artwork, trademarks and music belong to their respective rights holders. Screenshots illustrate the game and the HD features. The project license does not grant rights to the game or its assets.
- The Windows executable includes native code translated from the original DOS program. The original DOS executable, disc image, game data files and soundtrack are not supplied as separate files. Players must provide their own compatible copy. This is an unofficial fan project with no claim of endorsement by the game’s rights holders.
