# Changelog

All notable changes to this project. Format: [Keep a Changelog](https://keepachangelog.com/en/1.1.0/);
versions follow [SemVer](https://semver.org/).

## [Unreleased]

The project starts over on pcrecomp `main`.

### Changed
- The catalog comes from pcrecomp `rtti.py` + `disasm32` (6,850 functions,
  95.3% of `.text`) instead of an IDA export, and the lift from pcrecomp
  `drive32` (0 errors).
- The vendored pcrecomp snapshot (`tools/pcrecomp/`), the IDA-derived
  `config/` and the binary-derived `analysis/` files are gone from the repo;
  pcrecomp is found at `../pcrecomp` or `PCRECOMP`.

### Added
- A 32-bit host on pcrecomp `native32` (`src/runtime/host.c`): boots
  `Recoil.exe` through its CRT, MFC and engine init to the front end.
  `--run`, `--headless`, `--game`, `--watchdog` (with the stuck thread's
  stack), `--shot`, `--key`, `--click`, `--command`.
- In game: the intro movie, main menu, New Game, Campaign 1's briefing and
  its first mission in 3D, the tank driving on scripted input (`--key`,
  `--click` on native32's synthetic DirectInput, `--activate`).
- The settings key (`HKLM` read from `HKCU`, `--set NAME=N`), Indeo 5 with
  the VfW messages a function driver misses, `GetProcAddress` answered with
  native32's DirectDraw and DirectInput shims, and the engine's surface
  helper made to work under Windows' 16-bit display mitigation.
- `tools/catalog.py`, `run_lift.py`, `build.cmd`, and netlab helpers
  `tools/farm.sh`, `tools/lift.sh`, `tools/vm.sh`, `tools/vmrun.ps1`.
