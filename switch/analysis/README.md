# Analysis scripts and PC tests

The tools behind [docs/SWITCH_OPTIMIZATION.md](../../docs/SWITCH_OPTIMIZATION.md). They are working tools kept as they were used, not a
polished test suite, and **they contain no game code**: everything recompiled comes from your own `default.xex`.

## Logs and profiles (run from the repository root)
- `perf_windows.js run48 run49` — FPS, main thread and physics of runs, grouped by draw calls (`out/logs/<run>/stderr.txt`).
- `windows.js run54` — every 5 s window of one run on a line (runs from the repository root).
- `split_profile.js <profile.bin> <prefix>` — one file per profile of a run.
- `inc.pl <elf> <profile.bin> <main|sub_X> <N>` — inclusive and self shares, hottest stacks. The ELF must be of the same build.
- `par.pl <elf> <profile.bin> <sub_X>` — which callers a hot function is reached from.
- `overlap.pl <elf> <profile.bin>...` — does the main thread change the Havok world while the physics thread steps it.

## Reading and testing guest functions
The scripts expect to live in `out/analysis/` (paths are relative to that): copy this folder's contents there. They read the recompiler's
output from `out/analysis/gen42/on` (`relaxed_memory = true`) and `gen42/off` (`false`): run XenonRecomp on your `default.xex` with each setting.
- `callers.js sub_X ...` — direct callers. `gsk46/fn.js sub_X ...` — extracts a function as .cpp and .asm.
- `gsk46/closure.js sub_X ...` — a function with everything it calls, to compile it on the PC.
- `gsk46/` (perf47, collision kernel): `mk.js` builds the test, `mkfast.js` makes the console's fast dot product compile on the PC,
  `main.inc` holds the cases, `mut.js` breaks the native code on purpose to test the test. Needs the decrypted image in `dump/image.bin`.
- `walk48/` (perf48, list walks), `heap45/` (perf45, guest heap; `mk52.js` adds the block checks of perf52): the same idea. `walk48/mk.js` takes the recompiled walkers from
  `gen42/walk/t.cpp`, which is generated code and not included.
- `scene53/run.sh` (perf53): the game's own scene code with more than 4096 objects, before and after `scene_limits_switch.cpp`. Runs from the repository root.
- `mopp55/run.sh [mut]` (perf55): Havok's box query of a collision tree on random trees, recompiled against native. Runs from the repository root, after a build.
- `move54/run.sh [mut]` (perf54): Havok's step of one body, recompiled against native; `mut` also runs broken versions. Runs from the repository root, after a build.
- `node shaders60/cube.js <old GLSL> <new GLSL>` (perf58): every cube texture fetch of the game's shaders uses the standard face coordinates, so the simplified `cube` in `toolchains/shader_common_deko.h` is right. The two folders come from `toolchains/spirv_to_dksh.ps1 -KeepGlsl` before and after the change.
- `node upscale73/upscale.js <out.html> <input 1280x720> <truth 1920x1080> <upscale_ps.frag.glsl>...` (perf73): runs the docked mode's enlarging shader in a browser on a shrunk picture and prints how close it is to the original next to a linear enlargement (28.66 and 29.49 dB), and how many pixel groups are flat (cheap).
- `node fxaa61/fxaa.js <fxaa.frag.glsl> <out.html> [picture.jpg]` (perf61): runs the FXAA shader in a browser and prints the edge error before and after. The GLSL comes from `toolchains/engine_shader_to_dksh.ps1 -KeepGlsl`.
- `queue50/run.sh <exe>` (perf50, render command batches): needs nothing from the game; runs from the repository root.
- `guard49/` (perf49, Havok world check): put `havok_guard_switch.cpp` without its `ppc_context.h` line next to it as `guard.inc`, then `run.sh t`.
