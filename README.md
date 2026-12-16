# Contra Force Recomp (v1.3)

An unofficial PC port of the NES game **Contra Force (USA)**, made by static recompilation: the
game's 6502 code is translated to C (`tools/recomp.py`) and compiled into a native Windows program.
The NES picture, sound and MMC3 cartridge hardware are reimplemented in `src/` (PPU, APU, mapper).

**No game data is included.** You need your own dump of Contra Force (USA) (SHA-1
`e8240b1304ed1924ba6c43375a7c92f9fd717085`). Everything the build produces (`gen/`, `build/`,
`ContraForce.exe`) contains code derived from the ROM, so don't share it.

## Quick start
1. Install **Python 3** (https://www.python.org/downloads/) and **Build Tools for Visual Studio**
   (https://visualstudio.microsoft.com/downloads/) with the *Desktop development with C++* workload.
2. Put your `Contra Force (USA).nes` in this folder (or pick it when the builder asks).
3. Run **builder.exe**. It checks the ROM, recompiles the game and puts **ContraForce.exe** in this
   folder. Its settings (`contraforce.ini`), save states and screenshots are kept here too.
4. Start ContraForce.exe. **F2** (or L3 + R3 on a gamepad) opens the settings menu.

## Settings menu
Press **F2** (or Esc) on the keyboard, or **L3 + R3** on a gamepad. The game pauses while it is open.
Settings marked **[RESTART]** take effect after *Restart game* (in the menu) or the next launch.
Choosing an item plays the game's own confirm sound (the one heard when a commando is picked on the
player select screen), recorded from the game's sound driver at start-up.

- **Display**: fullscreen (borderless or exclusive), exclusive resolution up to **3840x2160 (4K)**,
  exclusive refresh rate **60 / 120 / 144 / 240 Hz**, render resolution up to 4K (supersampling),
  VSync, frame pacing (locks the game to 60/120/180/240 Hz for even motion), what the extra
  refreshes show on 120 Hz+ displays (repeat / black frame insertion / frame blending), aspect ratio,
  integer scaling, blurred border, FPS counter
- **Screen effects**: CRT aperture grille, slot mask, shadow mask (with curvature), scanlines, LCD
  grid, composite video; scanline / mask / bloom / vignette / frame blending strength; upscaling filters
- **Colour**: CRT-like colour profile, brightness, contrast, saturation, gamma
- **Enhancements**
  - **Widescreen 16:9**: *extended view* draws more of the level at the sides (only columns the
    game has actually loaded are shown, so nothing wrong ever appears), or *stretch* / *zoom*.
    The title screen, the intro and the player select screen fill the whole 16:9 picture too:
    their art is continued out from the screen's edges, following slanted stripes
  - **Remove sprite flicker**: no 8-sprites-per-line limit
  - **Remove slowdown**: gives the game 2x / 3x / 4x CPU time while the picture waits in vblank.
    In a measured stage 1 run, 142 of 900 frames lagged on original timing, 1 with 2x
  - Turbo A / Turbo B buttons with adjustable speed
- **Cheats**
  - **Starting lives** [RESTART]: 3 (original), 5, 7, 10, 30, 60 or 99 for each of the four characters. Restart the
    game for it to take effect (a continue picks it up too). The status bar and the Command Select screen show the real count,
    the life in play included: 30 lives start as x30, and x01 is the last one (the original showed
    one less, so its 3 lives started as x02)
- **Audio**: volume, sample rate [RESTART], latency [RESTART]
- **Keyboard / Gamepad** for players 1 and 2, every button rebindable (two keys per button);
  the first connected gamepad is player 1, the second player 2
- **Hotkeys**: save / load state (F5 / F7), screenshot (F12), fast forward (F4, hold), rewind (F3, hold,
  last 20 s). Each can be moved to F1, F3-F10 or F12 (a key already in use swaps over); F2 (menu) and F11
  (fullscreen) are fixed
- **Gamepad shortcuts** (Gamepad page): fast forward / rewind and save / load state each on the triggers or
  the shoulder buttons of any pad (defaults: RT / LT fast forward / rewind, RB / LB save / load)
- **Extras**: *View box*, *View cartridge* and *View manual* show them in 3D (see below)
- **Restart game** and **Quit game**, both with a confirmation

Default keys (player 1): arrows, X = A (jump), Z = B (fire), S / A = turbo A / B, Enter = Start,
Right Shift = Select. Gamepad: south = A, west = B, east / north = turbo.

## Extras: the box, the cartridge and the manual in 3D
Settings > Extras opens a 3D view of the box, the cartridge or the manual. Left-drag (or the right stick) turns it,
right-drag (left stick) moves it, the wheel (triggers, or +/-) zooms, R (Y) resets the view, C (X)
shows the controls, Esc / F2 (B, Start, or L3 + R3) goes back to the menu.

The manual is the full 16-page booklet. Turn its pages with a click on the left or right half,
Left / Right, Page Up / Down, or LB / RB; Space or A goes on to the next page.

Its pictures are read from `extras\` next to the exe (or the source tree's `extras\` when run from
`build\Release`). `tools\prepare_extras.py` (needs Pillow and numpy) makes them from `box art\`:
the six box faces from `box art\box\`, and the cartridge from
`box art\nes-cartridge\` (the binary FBX model inside `source\NESCartridge.zip` is read
by `tools\fbxfile.py`; its colour, normal, occlusion and roughness maps are used), with
`box art\cartridge\label.jpg` replacing the model's placeholder label. The manual's pages are
cut from the two-page scans in `box art\manual\`.

The pop-up messages (like the "Press F2 or L3 + R3 for settings" hint at start-up) and the 3D view's
text use the game's own font, read from the ROM when the game starts.

## Building by hand
Needs Windows 10/11 x64, Visual Studio 2022+ Build Tools (*Desktop development with C++*; the optional
*C++ Clang tools* component is used when installed, plain MSVC otherwise) and Python 3.8+.

```
build.bat "C:\path\to\Contra Force (USA).nes"
```
does what builder.exe does: recompiles the ROM to `gen\`, compiles in `build\`, and copies
`ContraForce.exe` + `SDL2.dll` to this folder. While you play, any code the recompiler had not reached
runs on the built-in interpreter and is logged to `entries_found.txt`; the next build folds those into
`config\entries.txt` and recompiles them too. `tools\builder\make_builder.bat` rebuilds builder.exe;
`tools\make_icons.py` (needs Pillow) rebuilds the icons from `res\*.png`.

## Testing
`ContraForce.exe --test --frames=N --press=Start@200+5,... --dump=F1,F2 [--ws=1] [--oc=N] [--lives=N]
[--render=1920x1080] [--menu=Down,Return,...] [--view=box|cart|manual[:LEAVESx100][@yaw,pitch,zoom][#]] [--notice] [--menusfx] [--wav]
--out=prefix` runs headless and writes screenshots, rendered shader images, menu images, 3D view
images and a log (including lag-frame counts).

## Layout
- `tools/recomp.py`: 6502 recompiler + generated interpreter; `config/banks.txt`: which PRG banks
  the game maps into each switchable window
- `src/rt.c`: dispatcher, I/O bus, interrupts, overclock, save states
- `src/ppu.c`, `src/apu.c`, `src/cart.c`: NES hardware; `src/widescreen.c`: 16:9 column tracking
- `src/main.c`, `src/video.c`, `src/menu.c`, `src/config.c`, `src/input_map.c`: frontend;
  `src/viewer.c`: the 3D box / cartridge view
- `tools/builder/`: builder.exe source
- `third_party/SDL2`: SDL2 (zlib licence, see `third_party/SDL2/COPYING.txt`)
