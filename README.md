# Sonic 2006 Switch Edition

**A Nintendo Switch fork of [MarathonRecomp](https://github.com/sonicnext-dev/MarathonRecomp).** MarathonRecomp is the
static recompilation of the Xbox 360 version of Sonic the Hedgehog (2006) for PC; this fork adds a Switch homebrew
backend (libnx + deko3d) and Switch-specific fixes and optimizations. The only target maintained here is the Switch
(`switch-Release` preset); the PC targets are inherited from upstream and not tested.

All credit for the recompilation goes to the MarathonRecomp, XenonRecomp and XenosRecomp authors (original README:
[docs/README_UPSTREAM.md](docs/README_UPSTREAM.md)). Licensed like the original (see `COPYING`).

**No game files are included.** You need your own copy of the game.

## Status
Playable on a Switch Lite (Atmosphère, title override): menus, cutscenes, Soleanna and the first levels. Main open
problem: FPS drops in physics-heavy places. Details, open issues and workflow: [docs/SWITCH_HANDOFF.md](docs/SWITCH_HANDOFF.md);
performance plan with measurements: [docs/SWITCH_PERF_PLAN.md](docs/SWITCH_PERF_PLAN.md); port overview by phase:
[docs/SWITCH_PORT.md](docs/SWITCH_PORT.md).

## Where the Switch code is
- `MarathonRecomp/gpu/plume_deko3d*` — deko3d renderer backend; `MarathonRecomp/apu/driver/audren_driver.*` — audio;
  `MarathonRecomp/os/switch/` — boot screen, native math replacements, platform code; `#ifdef __SWITCH__` elsewhere.
- `toolchains/switch.cmake`, `toolchains/spirv_to_dksh.ps1` (shaders → DKSH), `toolchains/*profile*.pl`, `toolchains/host_tools/`.
- `switch/patches/` — changes to the submodules (XenonRecomp, XenosRecomp, MarathonRecompResources), applied by
  `switch/apply_patches.ps1`. After changing a submodule, re-export its patch: `git -C <submodule> diff --binary > switch/patches/<name>.patch`.
- `switch/scripts/` — console workflow over MTP (upload, pull logs, screenshots) and shader/profile analysis.

## Build (Windows)
1. `git clone --recursive https://github.com/JatCool/sonic06-switch`
2. `powershell -File switch/apply_patches.ps1`
3. Put the game's `default.xex` in `MarathonRecompLib/private/`.
4. Install devkitPro (devkitA64, libnx, deko3d), then from the repository root:
   ```
   $env:DEVKITPRO='C:/devkitPro'; cmake --preset switch-Release -DCMAKE_INTERPROCEDURAL_OPTIMIZATION=OFF
   $env:TMP="$env:LOCALAPPDATA\Temp"; $env:TEMP=$env:TMP; cmake --build --preset switch-Release
   ```
5. Copy `out/build/switch-Release/MarathonRecomp/MarathonRecomp.nro` to `sdmc:/switch/MarathonRecomp/` and the game
   files to `sdmc:/switch/MarathonRecomp/game/`; launch through title override (hold R on a game).
