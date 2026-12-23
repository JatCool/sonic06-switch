# Sonic 2006 Switch Edition — notes for agents

This repository is a **Nintendo Switch fork of MarathonRecomp** (Sonic '06 static recompilation). Work here is about
the Switch build only: preset `switch-Release`, devkitPro (libnx + deko3d), code under `#ifdef __SWITCH__`.
Don't break the upstream PC code paths, but don't spend time on them.

Start every session by reading `docs/SWITCH_HANDOFF.md` ("Актуальний стан" — state and open problems, "Робочий цикл" —
build/upload/logs) and `docs/SWITCH_OPTIMIZATION.md` (what sped the game up, what did not, how to repeat it, what is next);
`docs/SWITCH_PERF_PLAN.md` is the full log of measurements per build, `docs/SWITCH_ARCHITECTURE.md` explains how the port works. Write to the user in Ukrainian.

- Build: `$env:TMP="$env:LOCALAPPDATA\Temp"; $env:TEMP=$env:TMP; cmake --build --preset switch-Release` (without TMP the
  compiler fails with "Cannot create temporary file in C:\WINDOWS\"). Fresh clone: run `switch/apply_patches.ps1` first.
- Submodule changes live as patches in `switch/patches/`; re-export after editing a submodule.
- Console loop (user's Switch over MTP from DBI): `switch/scripts/upload.ps1` (Windows asks "Confirm File Delete", the
  user clicks Yes; the script verifies the hash), the user plays, then `switch/scripts/pull.ps1 runNN` → `out/logs/runNN`.
  Keep each build's ELF (`out/logs/perfNN.elf`) to symbolize profiles and crash reports. `out/` is not in git.
- Measure FPS/frame time with the `perf:` line in `stderr.txt`, not only with the profiler (it adds CPU load).
- PC tests of native functions and profile scripts: `switch/analysis/` (its README says how to run them).
- Ukrainian letters: after any change to them or to where they are placed (`fontgen.cpp`, `ukrainian_patches.cpp`, the boot screen) run
  `node switch/localization/check_fonts.js` (0 errors) and look at the result next to Latin text, enlarged, before giving it to
  the user: same line, height, width, thickness and spacing. Each font has its own baseline, never reuse one for another.
- Never commit game files (`MarathonRecompLib/private/`, extracted game data).
