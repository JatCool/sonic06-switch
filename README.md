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

Tips: 1326 MHz CPU is enough for 60 FPS almost everywhere; for the heaviest places set the CPU to 1785 MHz and the GPU to
844 MHz in sys-clk (optional). Saves and settings live in `sdmc:/switch/MarathonRecomp/`.

Known issues (alpha): FPS drops to 48-58 in the heaviest places; a rare crash after long play; lens flares show through walls;
the sky can be black in a cutscene after a level; hitches while a level loads. Report problems with `sdmc:/switch/MarathonRecomp/stderr.txt`
and the newest file in `sdmc:/atmosphere/crash_reports/`.

### Встановлення (українською)
Потрібно: Switch з Atmosphère, ~6 ГБ вільного місця на SD-карті і **власна копія** Sonic the Hedgehog (2006) для Xbox 360 (ISO або тека `game` з ПК-версії).
1. Завантаж `sonic06-switch-<версія>.zip` з [Releases](https://github.com/JatCool/sonic06-switch/releases) і розпакуй на ПК.
2. Перетягни ISO гри на `EXTRACT_GAME_FROM_ISO.bat` (або скопіюй файли гри в `switch/MarathonRecomp/game/`, щоб там був `default.xex`).
3. Скопіюй теку `switch` у корінь SD-карти.
4. На консолі **затисни R під час запуску будь-якої гри** і вибери `MarathonRecomp` у меню homebrew. З альбому не працює.

## Status
Playable on a Switch Lite (Atmosphère, title override): menus, cutscenes, Soleanna, Wave Ocean and the desert level. At
1326 MHz CPU it holds 60 FPS almost everywhere and 52-58 on average in the heaviest places (many physics objects at once), with moments of about 48. In the game
the face buttons work by position, as on an Xbox pad (B jumps); in menus by label (A accepts, B goes back).

Known issues: a rare crash from corrupted guest memory (cause unknown; seen on the second run of Wave Ocean), lens flares
visible through walls, a black sky in the cutscene after Wave Ocean, hitches while a level loads.

- [docs/SWITCH_OPTIMIZATION.md](docs/SWITCH_OPTIMIZATION.md) — what made it fast, what did not, how to reuse it (Ukrainian)
- [docs/SWITCH_HANDOFF.md](docs/SWITCH_HANDOFF.md) — state, open problems, workflow; [docs/SWITCH_PERF_PLAN.md](docs/SWITCH_PERF_PLAN.md) — all measurements
- [docs/SWITCH_PORT.md](docs/SWITCH_PORT.md) — the port by phase

## Where the Switch code is
- `MarathonRecomp/gpu/plume_deko3d*` — deko3d renderer backend; `MarathonRecomp/apu/driver/audren_driver.*` — audio;
  `MarathonRecomp/os/switch/` — boot screen, native math replacements, platform code; `#ifdef __SWITCH__` elsewhere.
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
