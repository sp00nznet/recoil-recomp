# Recoil — Static Recompilation

A static recompilation of **Recoil** (1999, Zipper Interactive, published by
Virgin Interactive) to a native 32-bit Windows program, on
[pcrecomp](https://github.com/sp00nznet/pcrecomp)'s `native32` runtime.

Recoil is a hover-tank game on Zipper's **GameZ/GOS engine**, the engine of
MechWarrior 3 (1999) and Crimson Skies (2000). The three recomps share what
they learn about it, and the Direct3D layer they draw on.

## The remaster

- **Its window**: the game's 640x480x16 full screen stays in a resizable
  window instead. F11 or Alt+Enter gives borderless fullscreen, F10 opens a
  settings menu, and the window's place is kept in `recoil.ini` beside the
  program. This is pcrecomp's shared presenter, working on the game's own window.
- **Direct3D 5 on Direct3D 11**: the engine's DirectDraw 2 / Direct3D 2 calls
  are answered by pcrecomp's `gpu3d/d3d6` (its DirectX 5 path, pcrecomp
  #267). It needs no 16-bit display mode, no Windows compatibility shim, no
  Direct3D 5 driver and no wrapper.
- **The movies**: Indeo 5, played by the codec the game ships, installed for
  the process only (Windows has had no Indeo for years).

`--classic` leaves the window alone and draws through Windows' own DirectDraw
and Direct3D, as the original did.

Not yet: **Hor+**. The engine transforms, projects and clips its 3D itself to
its own 640x480 view: what reaches Direct3D is pre-transformed (`TLVERTEX`)
geometry, already cut at the picture's edges. Telling gpu3d to draw wider
(`g_d3d6.wide`) leaves the bars empty, as a 16:9 test run showed. A wider view
needs the engine's camera itself changed (its field of view and its clip to
the viewport) in the lifted code. Until then the 3D is the 640x480 picture
scaled to the window.

![Left to right and down: the main menu, New Game, the Campaign 1 briefing; the first mission with the tank driving forward, then turned and driven on to the sea wall](docs/screenshots/drive.png)

All from netlab's test VM (WARP, no GPU), taken by `--shot` through gpu3d.

## Getting Started

You need **your Recoil CD** (in a drive, or as a BIN/CUE or ISO image, or an
installed copy), Windows 10 or 11, and about 3 GB free. Nothing from the game
is in this repository or downloaded for you.

### The installer

Download the installer from the
[latest release](https://github.com/sp00nznet/recoil-recomp/releases/latest)
and run it. It asks for your disc (the drive, a folder holding its `.cue`/`.bin`
or `.iso`, or an installed copy), downloads this repository and pcrecomp, and
builds them with the setup script below, so the result is the same.

### The setup script

1. Download this repository (the green **Code** button, then **Download ZIP**)
   and unzip it somewhere with 3 GB free.
2. Double-click **`Setup.cmd`**.
3. Play with the **`Recoil`** shortcut in that folder.

The script checks for Python 3.10+ (`pefile`, `capstone`), git and the Visual
Studio 2022 C++ tools, and **asks** before installing any of them. It clones
pcrecomp beside the repo as `pcrecomp` (`main`); an existing `..\tools`
checkout, or `PCRECOMP`, is used instead. It finds the disc: a drive holding
it, or it asks. `Setup.cmd -GameDir D:\RECOIL.cue` skips the question, and
`-Yes` answers every install question. It unpacks the disc into `game\`
without running its installer, then catalogs, lifts and builds
`build\recoil.exe`. A rerun skips finished steps. If it stops, it says why,
with the details in `setup.log`. `setup.sh` (Linux, macOS) only says there is
no build there yet.

### By hand

Prerequisites: **Python 3.10+** with `pefile` and `capstone`, and **Visual
Studio 2022** (or its Build Tools) with *Desktop development with C++*, which
brings CMake and Ninja. These are the commands Setup runs.

```bat
:: 0. the toolkit, beside this repo
git clone https://github.com/sp00nznet/pcrecomp ..\pcrecomp
set PCRECOMP=%CD%\..\pcrecomp
py -3 -m pip install --user pefile capstone

:: 1. your disc -> game\   (a drive, a folder, a .cue/.bin or an .iso)
py -3 tools\gamefiles.py D:\path\to\RECOIL.cue

:: 2. the function catalog -> work\functions.json
py -3 tools\catalog.py

:: 3. the lift -> src\recomp\gen\
py -3 run_lift.py

:: 4. the host -> build\recoil.exe
set CMAKE_ARGS=-DPCRECOMP=%PCRECOMP%
build.cmd

:: 5. play
build\recoil.exe --run
```

`tools/gamefiles.py` reads the image without mounting it. It reads Mode 1 or
Mode 2 BIN files and plain ISOs. It unpacks the InstallShield cabinet
(`data1.cab`, its header inside) with pcrecomp's `isextract.py` and copies
`video\` beside it. `build.cmd` uses the 64-bit-hosted x86 compiler
(`amd64_x86`), because the 32-bit `cl.exe` runs out of heap on the lift.

## Usage

```
build\recoil.exe                    map Recoil.exe and bind its imports, then stop
build\recoil.exe --run              play: the game's launcher, then the game in a window (F10, F11)
build\recoil.exe --run --classic    the original: Windows' DirectDraw and Direct3D, no presenter
build\recoil.exe --run --fullscreen ...borderless fullscreen from the start
build\recoil.exe --game D:\recoil   use an install somewhere other than game\
```

The game starts in its launcher window, as it did in 1999. Pick a resolution
(640x480) and a card (Card 1, Direct3D) under Options the first time, then
choose Game > Start.

For tests (`tools/vm.sh` runs them on a netlab VM):

- `--command ID@S` posts a launcher menu command: Game > Start is 104,
  640x480 is 521, Card 1 is 40050.
- `--key DIK@S[+MS]` presses a DirectInput key: Up arrow 200, Left 203,
  Escape 1.
- `--click X,Y@S` moves the game's DirectInput cursor to X,Y and clicks. The
  engine scales the mouse by about 1.3: New Game is `273,78`, Start is
  `348,330`.
- `--activate S` brings the game's window back to the front.
- `--set NAME=N` seeds a setting under `HKCU\SOFTWARE\Zipper\RECOIL\1.0`.
- `--shot S FILE.bmp` saves the presented frame.
- `--wav FILE` mixes what the game plays into a WAV, so a muted run proves
  its sound.
- `--d3d6-log`, `--watchdog S` (with the stuck thread's stack), `--headless`,
  `--native-trace` and `--callbacks` are for debugging.

The first mission from a fresh start (it takes about 130 s to load on the
test VM's software renderer):

```
recoil --run --command 521@8 --command 40050@9 --command 104@12 --activate 30
       --key 1@36+100 --key 1@39+100 --key 1@42+100 --click 273,78@48 --click 348,330@55
       --key 200@130+8000 --key 203@142+1500 --key 200@145+8000 --shot 155 drive.bmp
```

## Status

**v0.1.0, pre-alpha.** The recompiled game plays its intro, reaches the main
menu and goes through New Game and the Campaign 1 briefing into the first
mission. There the tank drives and turns on scripted input, on Windows'
software renderer (WARP) in a VM. Its sound is proven by a muted run's WAV.
It has **not been played by a person on a real GPU yet**. It builds from
pcrecomp `main` (a23ba8b, #267, or later).

| Stage | State |
|---|---|
| Identify the binary | `Recoil.exe` (Visual C++ 6 + MFC42, DirectX 5-shaped: `IDirectDraw2`/`IDirect3D2`, no protection). The disc's 3Dfx Glide build (`3Dfx\recoil.exe`) is not lifted |
| Game files | unpacked from your disc, BIN/CUE or ISO by `tools/gamefiles.py`, with no installer and no registry |
| Function catalog (`rtti.py` + `disasm32`, no IDA) | 6,850 functions, 95.3% of `.text` |
| Lift (`run_lift.py`, `drive32`) | 4,549 bodies + 2,301 alias stubs, **0 errors**, 0 unimplemented instructions |
| Host (`build/recoil.exe`, 32-bit, pcrecomp `native32`) | 0 unresolved imports. The guest's module name and command line, the CD check answered by the game folder, the settings key read from `HKCU`, Indeo 5, `GetProcAddress` handing the engine native32's DirectDraw and DirectInput |
| Display | DirectDraw 2 / Direct3D 2 through pcrecomp `gpu3d/d3d6` on Direct3D 11. The full screen is kept in a window. No 16-bit display mode and no compatibility shim. Tested only on WARP in a netlab VM |
| Movies | Indeo 5 intro and briefing |
| Menus | the launcher (Game/Campaigns/Options/Help), the main menu, New Game, the briefing: driven by scripted commands, keys and mouse |
| In a mission | Campaign 1, Island Storm: the tank on the dock, its HUD, the terrain and the sea; it drives forward and turns on the arrow keys |
| Window | pcrecomp's presenter: resizable, F11/Alt+Enter, F10, `recoil.ini`. The 3D is the 640x480 picture scaled: **no Hor+** (see above) |
| Sound | DirectSound, the game's own mixing. The engine makes its DirectSound with `CoCreateInstance`, and the `--wav` tap holds the front end's and the mission's effects. **Music**: the disc's CD audio tracks, played through MCI; with no disc in a drive they are silent, which is not solved yet |
| `--classic` | the original path. It needs the 640x480x16 mode, which Windows grants only under its 16-bit compatibility shim; not tested since the move to the shared layer |
| Setup | proven from a fresh clone (9f39433) on the test VM as recomp-launcher runs it (`RECOMP_LAUNCHER=1`, `-Yes`, `-GameDir` a folder holding `RECOIL.CUE`/`.BIN`, Mode 2): Setup cloned pcrecomp `main` (a23ba8b) itself, unpacked the image, catalogued (6,850 functions, 95.3%), lifted (0 errors), built and made the shortcut in about 2.5 minutes, exit 0. That build, run as the shortcut runs it, reaches the main menu, the briefing and the first mission, and drives the tank on the script above (`docs/screenshots/fresh-clone.png`) |
| Not tried | the later campaigns, multiplayer, a real pad, A3D (`a3dapi.dll`) |

## What is not in this repo

The game, and anything made from it. `game/` (your install), `work/` (the
catalog and the lift statistics) and `src/recomp/gen/` (the lifted C) are
built on your machine and gitignored. Recoil is (c) 1999 Zipper Interactive /
Virgin Interactive.

## How it works

`src/runtime/host.c` maps `Recoil.exe` at its own base inside a 32-bit host
linked at 0x60000000. It binds the imports to the real Windows, DirectX and
the game's own MFC42 and MSVCP50, and runs every guest function as lifted C.

The engine's DirectDraw goes to `d3d6_attach` after `DirectDrawCreate`, and
from there pcrecomp's `gpu3d/d3d6` answers `IDirectDraw2`, `IDirect3D2`,
`IDirect3DDevice2` and the textures' handles on Direct3D 11. At the game's
first `PeekMessage`, its window is handed to pcrecomp's presenter.
`src/runtime/sound.c` is the `--wav` tap, MechWarrior 3's.

On the netlab farm, `tools/farm.sh` builds in the `recoil` slot,
`tools/lift.sh` catalogs and lifts on the builder, and `tools/vm.sh` runs the
build on a test VM: muted, and on the VM's desktop with `DESKTOP=1`, where
Direct3D has an adapter. Set `VM` to the test VM as `user@host`.

## License

MIT for the code in this repository. See [LICENSE](LICENSE), including its Scope
section: the grant does not cover Recoil itself or the lifted C.
