# Recoil — Static Recompilation

A static recompilation of **Recoil** (1999, Zipper Interactive, published by
Virgin Interactive) to a native 32-bit Windows program, on
[pcrecomp](https://github.com/sp00nznet/pcrecomp)'s `native32` runtime.

Recoil is a hover-tank game on Zipper's **GameZ/GOS engine**, the engine of
MechWarrior 3 (1999) and Crimson Skies (2000). The three recomps share what
they learn about it.

## Status: **early bring-up. The whole game lifts, builds and boots to its front end.**

| Step | State |
|---|---|
| Catalog (pcrecomp `rtti.py` + `disasm32`, no IDA) | 6,850 functions, 95.3% of `.text` |
| Lift (pcrecomp `drive32`) | 4,549 bodies + 2,301 alias stubs, **0 errors**, 0 unimplemented instructions |
| Build (clang-cl or MSVC, x86) | links; `recoil.exe` maps and binds `Recoil.exe`, 0 unresolved imports |
| Run | CRT, MFC `AfxWinMain`, the engine's init and its MFC front end (splash, Game/Campaigns/Options/Help menus) |
| Next | the game's video device: its default "Software - GameZ" at 320x240 fails on a modern display; the Direct3D path goes on pcrecomp's shared Direct3D 6 layer (`runtime/gpu3d/d3d6.c`) |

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
       [--key DIK@S[+MS]] [--click X,Y@S] [--command ID@S] [--native-trace] [--callbacks]
```

`--command` posts a front-end menu command (Game > Start is 104), `--shot`
saves a frame (the presented one, or the screen), `--headless` runs on a
desktop of its own that is never shown.

## How it works

`src/runtime/host.c` maps `Recoil.exe` at its own base inside a 32-bit host
linked at 0x60000000, binds its imports to the real Windows, DirectX and the
game's own MFC42 and MSVCP50, and runs every guest function as lifted C. What
it adds for this game: the guest's module name and command line, the CD check
answered by the game folder, DirectInput's instance handle, the Indeo 5 codec
registered for the process, and `freopen` of stdout/stderr kept on the host's
log (the engine reopens both as `recoil.out`/`recoil.err`).

## License

MIT for the code in this repository. See [LICENSE](LICENSE), including its Scope
section: the grant does not cover Recoil itself or the lifted C.
