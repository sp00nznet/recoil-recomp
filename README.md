# Recoil — Static Recompilation

A static recompilation of **Recoil** (1999, Zipper Interactive, published by
Virgin Interactive) to a native 32-bit Windows program, on
[pcrecomp](https://github.com/sp00nznet/pcrecomp)'s `native32` runtime.

Recoil is a hover-tank game on Zipper's **GameZ/GOS engine**, the engine of
MechWarrior 3 (1999) and Crimson Skies (2000). The three recomps share what
they learn about it.

## Status: **in game. Campaign 1's first mission runs and the tank drives on scripted input.**

| Step | State |
|---|---|
| Catalog (pcrecomp `rtti.py` + `disasm32`, no IDA) | 6,850 functions, 95.3% of `.text` |
| Lift (pcrecomp `drive32`) | 4,549 bodies + 2,301 alias stubs, **0 errors**, 0 unimplemented instructions |
| Build (clang-cl or MSVC, x86) | links; `recoil.exe` maps and binds `Recoil.exe`, 0 unresolved imports |
| Front end | the MFC launcher (Game/Campaigns/Options/Help); Game > Start opens the game |
| Game | intro movie (Indeo 5), main menu, New Game, the Campaign 1 briefing ("Island Storm"), the first mission in 3D at 640x480x16, the tank driving and turning on the arrow keys |
| Drawing | Windows' own DirectDraw 2 / Direct3D (the engine is DirectX 5-shaped: `IDirectDraw2`), not yet pcrecomp's shared Direct3D 6 layer, which answers `IDirectDraw4`/`IDirect3D3` |
| Next | the engine's DirectDraw 2 / Direct3D 2 on the shared layer (window, any resolution, no 16-bit display mode); sound unmuted |

Only the Direct3D build of the game is used. The disc also carries a 3Dfx
Glide build (`3Dfx\recoil.exe`); it is not lifted.

## What is not in this repo

No game files. Recoil is (c) 1999 Zipper Interactive / Virgin Interactive.
`Recoil.exe`, its data and anything derived from them (the function catalog,
the lifted C in `src/recomp/gen/`) stay on your machine, built from your own
copy of the game.

## Getting Started

You need your own Recoil CD (or an image of it) installed or unpacked into
`game/` (the folder holding `Recoil.exe`, `zbd\`, `maps\` and `video\`),
Python 3 with `capstone` and `pefile`, CMake, Ninja and Visual Studio 2022
(or the Build Tools) with the C++ x86 tools, and a pcrecomp checkout beside
this one (`../pcrecomp`, or set `PCRECOMP`).

```
py -3 tools/catalog.py        # work/functions.json, from game/Recoil.exe
py -3 run_lift.py             # src/recomp/gen/
build.cmd                     # build/recoil.exe
build\recoil.exe              # dry run: map and bind, no window
build\recoil.exe --run        # play
```

On the netlab farm, `tools/farm.sh` builds in the `recoil` slot,
`tools/lift.sh` catalogs and lifts on the builder, and `tools/vm.sh` runs the
build on a test VM (muted; `DESKTOP=1` for the VM's desktop, where Direct3D
has an adapter).

## Usage

```
recoil [--run] [--headless] [--game DIR] [--watchdog S] [--shot S FILE.bmp]
       [--key DIK@S[+MS]] [--click X,Y@S] [--command ID@S] [--activate S]
       [--set NAME=N] [--d3d6-log] [--classic] [--native-trace] [--callbacks]
```

`--command` posts a front-end menu command (Game > Start is 104, 640x480 is
521, Card 1 is 40050), `--key` presses a DirectInput key (Up arrow 200,
Escape 1), `--click` moves the game's DirectInput cursor to X,Y (the engine
scales the mouse by about 1.3: New Game is `273,78`, Start `348,317`),
`--activate` brings the game's window back to the front, `--set` seeds a
setting under `HKCU\SOFTWARE\Zipper\RECOIL\1.0`, `--shot` saves a frame
(the presented one, or the screen), `--headless` runs on a desktop of its
own that is never shown (Direct3D needs a real desktop).

The first mission, from a fresh start (about 130 s to load on the test VM):

```
recoil --run --command 521@8 --command 40050@9 --command 104@12 --activate 30
       --key 1@34+100 --key 1@37+100 --click 273,78@45 --click 348,317@52
       --key 200@130+8000 --shot 140 drive.bmp
```

## How it works

`src/runtime/host.c` maps `Recoil.exe` at its own base inside a 32-bit host
linked at 0x60000000, binds its imports to the real Windows, DirectX and the
game's own MFC42 and MSVCP50, and runs every guest function as lifted C. What
it adds for this game: the guest's module name and command line, the CD check
answered by the game folder, the settings key (`HKLM` is the installer's, read
from `HKCU` here), the Indeo 5 codec registered for the process (with the
driver messages Windows' VfW leaves out), `freopen` of stdout/stderr kept on
the host's log (the engine reopens both as `recoil.out`/`recoil.err`), and
`GetProcAddress` handing the engine native32's DirectDraw and DirectInput.

The 640x480x16 mode: Windows refuses it at first (E_NOTIMPL), then gives the
exe its 16-bit display mitigation (`DWM8And16BitMitigation`) and sets it from
then on. Under that shim a surface's interfaces share one reference count, and
the engine's make-a-surface function takes a Release's count as its error
code, so the host answers 0 for that one call.

## License

MIT for the code in this repository. See [LICENSE](LICENSE), including its Scope
section: the grant does not cover Recoil itself or the lifted C.
