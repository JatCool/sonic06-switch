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
5. Pick a language: English, Ukrainian (all text; voices stay English or Japanese) or one of the game's others.
   To change it later: Options → System → Language. The game then closes; start it again.

### Clocks (sys-clk)
Install [sys-clk](https://github.com/retronx-team/sys-clk) and set:

| | CPU | GPU | Memory |
|---|---|---|---|
| Handheld, 1280x720 | 1326 MHz | 691 MHz; 768 for the heaviest levels | the highest you have |
| Docked, 1920x1080 | 1326 MHz | 844 MHz | the highest you have |

- **Tested only on a Switch Lite with memory at about 2300 MHz**, which needs a modified sys-clk. The official one goes up to 1600 MHz;
  the game was not measured there, so it may need a higher GPU clock. The 1080p picture was tested on the same Lite with the
  Docked Mode option, not on a TV.
- At 691 MHz most of the game holds 60 FPS, but one level ran at 52-57 for about three minutes, held back by the GPU. By calculation
  768 MHz is about enough there, not tested. Wave Ocean, Dusty Desert and Soleanna hold 60 even at 614 MHz, with nothing to spare.
- On battery the official sys-clk limits the GPU to 460 MHz on the first Switch model and to 614 MHz on later ones, and to 768 MHz on a
  USB charger. 460 MHz is not enough for 60 FPS.
- The clocks belong to the game you hold R on: set them for that title.
- Without sys-clk the port asks for 1785 MHz CPU and 460 MHz GPU itself; sys-clk overrides that.

### Sysmodules and tools
| | Needed? | What for |
|---|---|---|
| Atmosphère with title override (hold R) | yes | gives the game enough memory |
| sys-clk | strongly advised | clocks, see above |
| Status Monitor | no | shows FPS, clocks and temperature |
| ReverseNX | no, has no effect | use Options → Video → Docked Mode for a 1920x1080 picture outside the dock |

### Settings file
Most settings are in the game: Options. `sdmc:/switch/MarathonRecomp/config.toml` also has:

| Section | Setting | Default | What it does |
|---|---|---|---|
| `[Video]` | `ShowFPS` | `false` | shows the frame rate on screen |
| `[Switch]` | `DockedMode` | `false` | 1920x1080 outside the dock too (same as in Options) |
| `[Switch]` | `Diagnostics` | `false` | records slow frames and performance profiles to the SD card, for reports; costs FPS |
| `[Switch]` | `PhysicsStepRate` | `0` | leave at 0 (the original 120 steps a second); 60 breaks the Wave Ocean bridge |

Shadows, reflections, anti-aliasing (FXAA) and V-Sync are fixed at the values tuned for the Switch.
Docked, 3D is drawn in 1280x720 and enlarged with a shader based on Qualcomm's Snapdragon GSR 1; the interface is drawn in 1920x1080.
Saves are in the same folder.

Known issues: short hitches while a level loads; 50-57 FPS on the Wave Ocean bridge with the orca and, at 691 MHz GPU, in the heaviest level seen so far. Not every level has been
played through. Report problems with `sdmc:/switch/MarathonRecomp/stderr.txt`
and the newest file in `sdmc:/atmosphere/crash_reports/`.

### Встановлення (українською)
Потрібно: Switch з Atmosphère, ~6 ГБ вільного місця на SD-карті і **власна копія** Sonic the Hedgehog (2006) для Xbox 360 (ISO або тека `game` з ПК-версії).
1. Завантаж `sonic06-switch-<версія>.zip` з [Releases](https://github.com/JatCool/sonic06-switch/releases) і розпакуй на ПК.
2. Перетягни ISO гри на `EXTRACT_GAME_FROM_ISO.bat` (або скопіюй файли гри в `switch/MarathonRecomp/game/`, щоб там був `default.xex`).
3. Скопіюй теку `switch` у корінь SD-карти.
4. На консолі **затисни R під час запуску будь-якої гри** і вибери `MarathonRecomp` у меню homebrew. З альбому не працює.
5. Вибери мову. Українською перекладено весь текст, озвучення лишається англійським або японським. Змінити потім: «Налаштування» → мова; гра закриється, запусти її знову.

**Частоти в sys-clk** (став їх для тієї гри, на якій затискаєш R):

| | CPU | GPU | Пам'ять |
|---|---|---|---|
| У руках, 1280x720 | 1326 МГц | 691 МГц; 768 для найважчих рівнів | найвища, яку маєш |
| У доку, 1920x1080 | 1326 МГц | 844 МГц | найвища, яку маєш |

- Перевірено лише на Switch Lite з пам'яттю близько 2300 МГц, для цього потрібна змінена збірка sys-clk. Офіційна дає до 1600 МГц: там не міряли, може знадобитися вища частота GPU.
- 1080p перевірено на тому ж Lite через «Режим дока», не на телевізорі.
- На 691 МГц майже вся гра тримає 60 FPS, але один рівень близько трьох хвилин ішов на 52-57: бракувало GPU. За розрахунком там приблизно досить 768 МГц, не перевірено. Wave Ocean, Dusty Desert і Солеанна тримають 60 і на 614 МГц, без запасу.
- Без зарядки офіційний sys-clk обмежує GPU: 460 МГц на першій моделі Switch (для 60 FPS замало) і 614 МГц на новіших.
- ReverseNX на гру не діє. Щоб мати 1920x1080 без дока, увімкни «Режим дока» в налаштуваннях графіки.
- Решта параметрів `config.toml` — у таблиці [Settings file](#settings-file) вище.

Відоме: короткі ривки під час завантаження рівня; 50-57 FPS на мосту з касаткою у Wave Ocean. Пройдено не всі рівні.

## Status
**Version 1.1.** Played on a Switch Lite (Atmosphère, title override): menus, cutscenes, Soleanna, Wave Ocean, Dusty Desert.
At 1326 MHz CPU and 691 MHz GPU it holds 60 FPS almost everywhere at 1280×720 with anti-aliasing, with the original physics
rate. Text can be in Ukrainian. In the game the face buttons work by position, as on an Xbox pad (B jumps); in menus by label (A accepts, B goes back).

Known issues: hitches while a level loads (0.3-1.6 s); 50-57 FPS on the Wave Ocean bridge with the orca.

## How it works
Not an emulator: the game's Xbox 360 program is translated to C++ on a PC and compiled for the Switch, its shaders too. The port
stands in for everything the game expects from the Xbox.

```mermaid
flowchart LR
    subgraph PC["On a PC, once"]
        X["default.xex<br/>PowerPC program"] --> R["XenonRecomp"] --> C["C++"]
        S["Xbox 360 shaders"] --> T["XenosRecomp<br/>and uam"] --> D["deko3d shaders"]
        C --> N["MarathonRecomp.nro"]
        D --> N
        P["The port's code"] --> N
    end
    subgraph SW["On the Switch"]
        G["The game's code"] --> K["Port: memory, threads, files,<br/>Direct3D, sound, input"]
        K --> L["libnx and deko3d"]
        F["Your game files<br/>on the SD card"] --> K
    end
    N --> G
```

Memory, threads, one frame, the GPU's work and the translation, with diagrams: [docs/SWITCH_ARCHITECTURE.md](docs/SWITCH_ARCHITECTURE.md) (Ukrainian).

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
- `switch/localization/` — the Ukrainian translation: text, letters, labels and their tools ([README](switch/localization/README.md)).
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

## Credits
- MarathonRecomp, XenonRecomp and XenosRecomp by their authors; see [docs/README_UPSTREAM.md](docs/README_UPSTREAM.md).
- Ukrainian letters are drawn from [Rubik](https://github.com/googlefonts/rubik), Copyright (c) 2015 by Hubert & Fischer, SIL Open Font License 1.1.
- The enlarging shader follows [Snapdragon Game Super Resolution](https://github.com/SnapdragonGameStudios/snapdragon-gsr),
  Copyright (c) 2023, Qualcomm Innovation Center, Inc., BSD-3-Clause: full text in [docs/THIRD_PARTY_NOTICES.md](docs/THIRD_PARTY_NOTICES.md).
