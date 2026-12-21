# Sonic 2006 Switch Edition

A Nintendo Switch (homebrew, libnx + deko3d) port of [MarathonRecomp](https://github.com/sonicnext-dev/MarathonRecomp),
the static recompilation of Sonic the Hedgehog (2006). All credit for the recompilation goes to the MarathonRecomp
authors; this repository adds the Switch backend on top of it. Licensed like the original (see `COPYING`).

You need your own copy of the game: no game files are included.

## Build
1. `git clone --recursive https://github.com/JatCool/sonic06-switch` (or `git submodule update --init --recursive`).
2. `powershell -File switch/apply_patches.ps1` — the port's changes to XenonRecomp, XenosRecomp and the resources.
3. Put the game's `default.xex` in `MarathonRecompLib/private/`.
4. Install devkitPro (devkitA64, libnx, deko3d), then from the repository root:
   ```
   $env:DEVKITPRO='C:/devkitPro'; cmake --preset switch-Release -DCMAKE_INTERPROCEDURAL_OPTIMIZATION=OFF
   $env:TMP="$env:LOCALAPPDATA\Temp"; $env:TEMP=$env:TMP; cmake --build --preset switch-Release
   ```
5. Copy `out/build/switch-Release/MarathonRecomp/MarathonRecomp.nro` to `sdmc:/switch/MarathonRecomp/` and the game
   files to `sdmc:/switch/MarathonRecomp/game/`; launch through title override (hold R on a game).

Status, workflow and open problems: [docs/SWITCH_HANDOFF.md](../docs/SWITCH_HANDOFF.md), performance plan:
[docs/SWITCH_PERF_PLAN.md](../docs/SWITCH_PERF_PLAN.md).
