# Sonic 2006 Switch Edition

**A Nintendo Switch fork of [MarathonRecomp](https://github.com/sonicnext-dev/MarathonRecomp).** MarathonRecomp is the
static recompilation of the Xbox 360 version of Sonic the Hedgehog (2006) for PC; this fork adds a Switch homebrew
backend (libnx + deko3d) and Switch-specific fixes and optimizations. The only target maintained here is the Switch
(`switch-Release` preset); the PC targets are inherited from upstream and not tested.

All credit for the recompilation goes to the MarathonRecomp, XenonRecomp and XenosRecomp authors (original README:
[docs/README_UPSTREAM.md](docs/README_UPSTREAM.md)). Licensed like the original (see `COPYING`).

**No game files are included.** You need your own copy of the game.

## Install (players)
You need: a Switch with Atmosphère custom firmware, about 6 GB free on the SD card, and **your own copy** of
Sonic the Hedgehog (2006) for Xbox 360 as an ISO (or the `game` folder of an installed PC Marathon Recompiled).

1. Download `sonic06-switch-<version>.zip` from [Releases](https://github.com/JatCool/sonic06-switch/releases) and unzip it on your PC.
2. Add the game files (pick one):
   - drag your game **ISO** onto `EXTRACT_GAME_FROM_ISO.bat` (Windows; takes a few minutes), or
   - copy the contents of the disc / of the PC version's `game` folder into `switch/MarathonRecomp/game/`
     (so that `switch/MarathonRecomp/game/default.xex` exists).
3. Copy the `switch` folder to the root of the SD card (merge with the existing one).
4. On the Switch: **hold R while starting any installed game** (title override, full memory), then pick
   `MarathonRecomp` in the homebrew menu. Starting from the album/applet mode does not work: not enough memory.

Tips: set the CPU to 1326 MHz and the GPU to 691 MHz in sys-clk (614 MHz also holds 60 FPS, with nothing to spare in heavy
scenes). Anti-aliasing (FXAA) is on; turn it off in Options → Video. Saves and settings live in `sdmc:/switch/MarathonRecomp/`.

Known issues: short hitches while a level loads; 50-57 FPS on the Wave Ocean bridge with the orca. Not every level has been
played through. Report problems with `sdmc:/switch/MarathonRecomp/stderr.txt`
and the newest file in `sdmc:/atmosphere/crash_reports/`.

### Встановлення (українською)
Потрібно: Switch з Atmosphère, ~6 ГБ вільного місця на SD-карті і **власна копія** Sonic the Hedgehog (2006) для Xbox 360 (ISO або тека `game` з ПК-версії).
1. Завантаж `sonic06-switch-<версія>.zip` з [Releases](https://github.com/JatCool/sonic06-switch/releases) і розпакуй на ПК.
2. Перетягни ISO гри на `EXTRACT_GAME_FROM_ISO.bat` (або скопіюй файли гри в `switch/MarathonRecomp/game/`, щоб там був `default.xex`).
3. Скопіюй теку `switch` у корінь SD-карти.
4. На консолі **затисни R під час запуску будь-якої гри** і вибери `MarathonRecomp` у меню homebrew. З альбому не працює.

Радимо в sys-clk: CPU 1326 МГц, GPU 691 МГц (614 теж досить, але без запасу). Згладжування вимикається в Options → Video.
Відоме: короткі ривки під час завантаження рівня; 50-57 FPS на мосту з касаткою у Wave Ocean. Пройдено не всі рівні.

## Status
**Version 1.0.** Played on a Switch Lite (Atmosphère, title override): menus, cutscenes, Soleanna, Wave Ocean, Dusty Desert.
At 1326 MHz CPU and 614 MHz GPU it holds 60 FPS almost everywhere at 1280×720 with anti-aliasing, with the original physics
rate. In the game the face buttons work by position, as on an Xbox pad (B jumps); in menus by label (A accepts, B goes back).

Known issues: hitches while a level loads (0.5-1.3 s at worst); 50-57 FPS on the Wave Ocean bridge with the orca.

- [docs/SWITCH_OPTIMIZATION.md](docs/SWITCH_OPTIMIZATION.md) — what was rewritten, what made it fast, what did not, traps, what to improve (Ukrainian)
- [docs/SWITCH_HANDOFF.md](docs/SWITCH_HANDOFF.md) — state, open problems, workflow; [docs/SWITCH_PERF_PLAN.md](docs/SWITCH_PERF_PLAN.md) — all measurements
- [docs/SWITCH_PORT.md](docs/SWITCH_PORT.md) — the port by phase

## Where the Switch code is
- `MarathonRecomp/gpu/plume_deko3d*` — deko3d renderer backend; `MarathonRecomp/apu/driver/audren_driver.*` — audio;
  `MarathonRecomp/os/switch/` — boot screen, native math and physics replacements, fixes of the game's own bugs, platform code; `#ifdef __SWITCH__` elsewhere.
- `toolchains/switch.cmake`, `toolchains/spirv_to_dksh.ps1` (shaders → DKSH), `toolchains/*profile*.pl`, `toolchains/host_tools/`.
- `switch/patches/` — changes to the submodules (XenonRecomp, XenosRecomp, MarathonRecompResources), applied by
  `switch/apply_patches.ps1`. After changing a submodule, re-export its patch: `git -C <submodule> diff --binary > switch/patches/<name>.patch`.
- `switch/scripts/` — console workflow over MTP (upload, pull logs, screenshots) and shader/profile analysis.
- `switch/analysis/` — PC tests of the native functions against the recompiled ones, log and profile scripts.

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
