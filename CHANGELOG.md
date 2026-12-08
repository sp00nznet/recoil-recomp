# Changelog

All notable changes to this project. Format: [Keep a Changelog](https://keepachangelog.com/en/1.1.0/);
versions follow [SemVer](https://semver.org/).

## [Unreleased]

## [0.1.0] - 2026-12-07

The project starts over on pcrecomp `main`, and runs: the intro, the menus,
Campaign 1's first mission, the tank driving on scripted input, drawn by
pcrecomp's shared Direct3D layer in a window.

### Added
- In game: the intro movie (Indeo 5), the main menu, New Game, the Campaign 1
  briefing ("Island Storm") and its first mission in 3D, with the tank driving
  and turning on scripted arrow keys. Tested on Windows' software renderer
  (WARP) in a netlab VM.
- Drawing on pcrecomp's `gpu3d/d3d6` (its DirectX 5 path, pcrecomp #267,
  a23ba8b): the engine's `IDirectDraw2`/`IDirect3D2` on Direct3D 11. Its
  640x480x16 full screen is kept in a window, so it needs no 16-bit display
  mode and no Windows compatibility shim (`d3d6_attach` after
  `DirectDrawCreate`).
- The remaster: pcrecomp's presenter on the game's window (resizable,
  F11/Alt+Enter, F10, `recoil.ini`), with the window's size passed to gpu3d;
  `--classic` for the original path. No Hor+: the engine projects and clips
  to its own 640x480 view before Direct3D sees it (README).
- `--wav FILE` (`src/runtime/sound.c`, MechWarrior 3's): what the game plays
  through DirectSound, mixed at each buffer's Play into a WAV, so a muted run
  proves its sound. The engine makes its DirectSound with `CoCreateInstance`,
  and the tap goes on that one too.
- A 32-bit host on pcrecomp `native32` (`src/runtime/host.c`):
  - the guest's module name and command line;
  - the CD check answered by the game folder;
  - the settings key (`HKLM` read from `HKCU`, `--set NAME=N`);
  - Indeo 5, with the VfW messages a function driver misses;
  - `GetProcAddress` answered with native32's DirectDraw and DirectInput shims.
- Test hooks: `--key`, `--click` and `--activate` (native32's synthetic
  DirectInput), `--command` (the launcher's menu), `--shot`, `--watchdog`
  with the stuck thread's stack, `--headless`, `--d3d6-log`.
- Release files:
  - `Setup.cmd -GameDir <drive, .cue/.bin, .iso or folder> -Yes`, in the house
    pattern: recomp-launcher's `RECOMP_LAUNCHER=1`, pcrecomp cloned beside the
    repo as `pcrecomp`, the Build Tools offered, the `Recoil` shortcut;
  - `tools/gamefiles.py`, which reads Mode 1 or Mode 2 BIN files and ISOs
    without mounting them and unpacks `data1.cab`, its header inside, with
    pcrecomp's `isextract.py`;
  - `setup.sh` (it only says there is no build there yet);
  - `launcher/launcher.json` and the installer workflow.
  Proven from a fresh clone on the test VM (`RECOMP_LAUNCHER=1`, a folder
  holding the BIN/CUE, pcrecomp `main` a23ba8b cloned by Setup): exit 0 in
  about 2.5 minutes. That build reaches the first mission and drives.
- netlab helpers: `tools/farm.sh`, `tools/lift.sh`, `tools/vm.sh` (`VM` names
  the test VM), `tools/vmrun.ps1`.

### Changed
- The catalog comes from pcrecomp `rtti.py` + `disasm32` (6,850 functions,
  95.3% of `.text`) instead of an IDA export. The lift comes from pcrecomp
  `drive32` (4,549 bodies + 2,301 alias stubs, 0 errors).
- The vendored pcrecomp snapshot (`tools/pcrecomp/`), the IDA-derived
  `config/` and the binary-derived `analysis/` files are gone from the repo.
  pcrecomp is found at `../pcrecomp` or `PCRECOMP`.

### Removed
- The workarounds for Windows' own DirectDraw 2, now unneeded on the shared
  layer: the host's answer of 0 to the engine's make-a-surface Release
  (Windows' 16-bit display mitigation shares one refcount between a
  surface's interfaces), and the reliance on that mitigation for the
  640x480x16 mode.
