# Review of the Switch performance plan (after run35 / run36)

Scope: `docs/SWITCH_PERF_PLAN.md`, `docs/SWITCH_HANDOFF.md` ("Актуальний стан"), logs `out/logs/run35`, `out/logs/run36`
(`stderr.txt`, `hitches.bin`), ELFs `perf35.elf` / `perf36.elf`, generated code, `image.bin` (read only).
Nothing inside `D:\MarathonRecomp` was changed. Helper scripts used for every number below are in
`out/analysis/fable_work/` (не в git; розшифрований образ гри — `out/analysis/dump/image.bin`) (`parse.js`, `corr.js`, `hit.pl`, `hitmain.pl`, `hitcount.pl`, `tree.pl`, `paths.pl`, `fn.sh`, `timers.js`, `vt.js`, `xref.js`).

Marking: **[V]** = verified here (code address / file:line / log), **[H]** = hypothesis, **[S]** = from a web source, not checked by me.

---

## 0. The ten things that matter

1. **[V] The game runs in slow motion whenever FPS < 60.** `sub_825EA610` sets `dt = 1/60` unless `DocMarathonImp::m_VFrame`
   (+0xD0) is set and `dt <= 1/6`, then clamps by `m_MaxTimeStep` (+0xE8). Game speed = fps/60. In run35 at 1326 MHz the heavy
   places ran at 34-48 FPS = **57-80 % speed**; in run36 at 52-58 FPS = 87-97 %. Every earlier build (30-45 FPS on the level) was
   slower still. This alone explains "Sonic falls faster, boxes fly apart faster" — see §2. It must be ruled out with an
   equal-FPS A/B test before any reverse engineering of Havok internals.
2. **[V] The player cannot fall faster because of Havok.** The player is not a Havok dynamic body: RTTI has
   `Player::Gravity`, `Player::PostureControl`, `IPostureSupportRayTemplate<GroundRayListener>` and only shape-cast / intersect
   listeners; the frame dt it integrates with is the fixed 1/60. No game class derives from `hkAction` or a per-step world
   listener (RTTI list of Havok bases the game derives from: `hkCollisionListener`, `hkPhantomOverlapListener`,
   `hkBroadPhaseBorder`, `hkWorldDeletionListener`, `hkBvAgent`, `hkCollisionFilter`, `hkBvShape`, `hkPhantomCallbackShape`,
   vehicle classes). `WorldHavok::Update` (`sub_82587AA8`) calls its own listeners once per frame with the frame dt, not per step.
3. **[V] Worst hitches are single very long Havok calls, and the plan does not mention them.** In 70-80 % of 5-second windows
   at 1326 MHz there is a `stepDeltaTime` call of ≥ 20 ms (median of the per-window maximum: 47 ms in run35, 35 ms in run36,
   with an average of only 1-6 ms per frame). The slowest frame of the window is that call + 6-9 ms in ~80 % of windows whose
   slowest frame is ≥ 33 ms (run35@1326: 18 of 22; run36@1326: 11 of 14). `PhysicsStepRate = 60` does not remove them.
   `hitches.bin` shows the physics thread on-CPU in one path during these: collide `sub_8286D470` → narrowphase `sub_8286B7E0`
   → `sub_828762A0` → bvTree agent `sub_8285D8D0` → bv agent `sub_82862E28` → GSK `sub_82865848` → `sub_8287E970`.
4. **[V] "Active islands" is a poor cost metric.** Physics ms per island per frame ranges 0.03-0.55 (run35@1326) —
   e.g. 25 islands → 13.8 ms, 190 islands → 7.7 ms. corr(physics, islands) = 0.28-0.48. Island size is known now:
   `hkSimulationIsland` +0x3C / +0x40 = entity array / count, +0x0C = 0 means "no constraints" (single-object path),
   +0x64 / +0x68 = actions (from `sub_82837988`).
5. **[V] The functions the plan calls "solver hot functions" are narrowphase.** `sub_8287E970` is the GSK core (called from
   the `LtGsk` agent `sub_82865848` and the predictive agent `sub_8287F6A0`), `sub_8285A0B0` is the shape-collection agent
   (`TtShapeCollection`). The solver is `sub_8284B5B0` (`Ltsolver/Stsolve`). In the only symbolized profile with physics load
   (run31/perf31): collide 75 % of the step, narrowphase 62 %, whole integrate 22 %, solver 9 %. **Solver 8 → 4 iterations
   can give at most ~5 % of the step** in such scenes, with a behaviour risk. Demote it. The hitch captures (heavier gameplay,
   biased to long steps) agree: of the samples inside the step, collide is 88-90 %, the GSK core 38-50 %, the solver 4-6 %,
   TOI handling 0 % (run36: 213 samples, run35: 249).
6. **[V] Havok 3.3 in this binary does have a multithreaded simulation.** `hkWorld` ctor `sub_8282F748` switches on
   `cinfo+0x95` (1…9); the game writes 4, or 9 if `params+20` is set (`sub_825871E8`). Type 9 = `sub_8283BD78`, vtable
   `0x8207D5F0`: `resetThreadTokens` `sub_8283B4A0`, `getThreadToken` `sub_8283B9A8`, worker entry `sub_8283D908`, step
   `sub_8283DA58` → `sub_8283CF90` → `sub_8283C0A0` (timers `StBuild Jobs`, `StInit nCpu`, `TtNarrowPhase`), job loop
   `sub_8284C520` / `sub_8284CA80` (`TtGetNextJob`, `TtWaitForSignal`). The `m_IsDynamicUpdateRate` branch of
   `WorldHavok::Update` is exactly that token API used from one thread. Plan item "no multithreading before 4.x" is wrong.
   Usable or not is unknown (the game ships with it off; its collision callbacks were never run in parallel) — research item.
7. **[V] `cinfo+0x68` is not the simulation type.** It is copied to `world+0x2EC` and turned into two flags for the
   collision-input setup (`== 2`, `>= 1`) — a contact-point mode. Simulation type is `cinfo+0x95` (default 4 in `sub_82833140`).
8. **[V] Havok's own profiling timers are compiled in and cost time while disabled.** Every timer site does two
   `KeTlsGetValue` calls (1967 call sites in the generated code). `KeTlsGetValue` is a function-local
   `thread_local std::vector` (`kernel/xboxkrnl.cpp:265-282`). In the run31 profile `__imp__KeTlsGetValue` is 1.2 % of the
   physics thread's samples = **~4.4 % of its busy time** (12 samples of 986: noisy, ±1.5 %); in the hitch captures it is
   on the stack in 2.8-4.2 % of the samples inside the step. Cheap fix; and the same timers
   can be switched on to get an exact breakdown of the step without the sampling profiler.
9. **[V] All guest memory accesses are `volatile`** (`generated/ppc/ppc_context.h:38-88`), including the guest stack. PPC has
   no GPR↔FPR move, so every int↔float conversion is a real store + load. **[H]** Making r1-relative accesses non-volatile
   is worth 1-4 % of guest code.
10. **[V] The main thread, not physics, is the long pole for 1326 MHz.** own = `main − wait` ≈ 7.5 + 4.3 ms per 100 active
    islands at 1326 (r = 0.82-0.89 in both runs). At 236 islands own = 18.7 ms: over budget with zero physics. But islands
    are not the only driver: run36@1785 has own growing 8.7 → 14.0 ms over 90 s with 21-62 islands (r = 0.32 there).

License note (organization policy): `COPYING` in the repository is **GPL-3.0** (MarathonRecomp upstream), and UnleashedRecomp
is GPL-3.0 too [S]. That conflicts with "commercial software, no copyleft in production" for the project as a whole — this
needs a decision by the owner, it is not something this review can resolve. Nothing below proposes copying code from
GPL/AGPL projects; `o1heap` (already in `thirdparty/`, MIT) and XenonRecomp (MIT [S]) are fine. Havok and game code are
proprietary: only addresses and timer names are quoted.

---

## 1. Re-derivation from the logs

Parsed all `perf:` / `jobs` lines (run35: 311 windows, run36: 85). Windows with ≥ 0.9 Havok steps/frame only.

| | run35 1785 | run35 1326 | run36 1785 | run36 1326 |
|---|---|---|---|---|
| windows | 24 | 27 | 53 | 20 |
| corr(own, islands) | 0.87 | 0.82 | 0.32 | 0.89 |
| own ≈ a + b·islands/100 (ms) | 5.8 + 4.0 | 7.2 + 4.0 | 8.3 + 1.8 | 7.7 + 4.5 |
| corr(physics, islands) | 0.28 | 0.39 | 0.46 | 0.48 |
| corr(wait, physics) | 0.81 | 0.96 | 0.37 | 0.79 |
| corr(fps, main) | −0.77 | −0.95 | −0.40 | −0.86 |
| windows < 57 FPS | 4 | 14 | 2 | 6 |
| … where own alone ≥ 13 ms | 1 | 4 | 2 | 3 |
| max `main` at ≥ 59.5 FPS / min at < 57 FPS | 13.9 / 12.9 | 13.7 / 13.3 | 15.8 / 17.3 | 14.0 / 16.2 |
| physics ms per island (min-max) | 0.016-0.38 | 0.041-0.55 | 0.008-0.28 | 0.029-0.24 |
| slowest Havok call per window, median | 27 ms | 47 ms | 9 ms | 35 ms |

What this says:

- **[V] Frame budget.** FPS starts to fall when `main` passes ≈ 16 ms (run36). In run35 drops already appear at 13 ms —
  those windows are averages over frames with a few very long ones (see hitches), not a lower budget. Target `main ≤ 15 ms`
  in the plan is right.
- **[V] run35 (120 steps/s) at 1326: 10 of 14 drop windows are physics-driven** (own 7.5-10 ms, wait 8-13 ms), several with
  only 25-65 islands. The remaining 4 are own-driven (own 13-16 ms, 134-191 islands).
- **[V] run36 (60 steps/s) at 1326: 6 drop windows**, 3 with own ≥ 13 ms; the worst (42.4 FPS) is own 18.7 + wait 5.1.
- **[V] Overlap.** For the physics thread `step − waited` = 3.7-5.4 ms (run36@1326, 8 windows) and `physics − wait` =
  0.7-4.6 ms (run35@1326). So 4-5 ms of main work runs between `StepAll` and the await in heavy scenes. In the run31 profile
  (light scene) the mode update `sub_82581850` is only 1.8 % of main samples and the task tree `sub_82581D50 → sub_82581120`
  is 51 %, *after* the await. So what overlaps in heavy scenes is not known → measure the phases (§4, step 1).
- **[V] Other job groups cost the main thread 0.6-2.5 ms of pure waiting** (run36@1326, avg 1.5): `FrustumCullingThread`
  (job `825F1068`, one of five threads does 0.8-1.2 ms, the main thread waits 0.8-1.1), `UpdateResourceInFrustumThread`
  (`825F12F8`, 0.3-0.5), `FrameSynchronizerThread` (`825F01F8`, 0.3-0.4). Class names are from RTTI at vtable−4.
  The job's serial work is as long as the wait, so running it inline gains nothing; only overlapping it with later main work
  would, which needs code reading. Low priority; do not chase wake-up latency.
- **[V] `402EDF10` / `402EDFB0` are `NoSyncThread`** (vtable `0x8204D3F0`, loop `sub_82586C00` with `+57 == 0`: `Step()` is
  called back to back without waiting for a start event). Their "step" equals the frame period in every window
  (16.6-16.7 ms at 60 FPS, 23.7 at 42 FPS). That means they never leave `Step`, i.e. they block inside once per frame; it is
  not evidence of burning CPU. Plan item "remove background threads" has no basis yet: print thread CPU time first
  (`svcGetInfo(InfoType_ThreadTickCount)`).
- **[V] A second driver of main's own work exists.** run36@1785, 18 consecutive windows: own 8.7 → 14.0 ms, islands 21-62,
  physics 0.7-2.7 ms. At 1326 that scene would sit at ~17-19 ms. The log cannot say what it is (place, draw calls, task count).
  Add counters (draw calls per frame, task count) to `perf:`.

### Hitches (`hitches.bin`, first 200 hitches of each run — the recorder stops at 200, `plume_deko3d.cpp:442-445`)

Main-thread samples by state (hitches with ≥ 2 samples):

| main is… | run35 | run36 |
|---|---|---|
| on CPU | 33 hitches / 91 samples | 46 / 188 |
| waiting on a game thread (`sub_82586AC0`) | 31 / 144 | 24 / 96 |
| reading files | 3 / 66 | 4 / 46 |
| decompressing | 2 / 61 | 2 / 73 |
| GPU memory | 2 / 4 | 1 / 34 |
| stdio lock (log write) | 1 / 24 | 1 / 23 |

- **[V] Waiting on physics is the largest gameplay hitch class**, and the physics thread is computing, not descheduled
  (stacks end in `sub_8287E970 < sub_82865848 < sub_82862E28 < sub_8285D8D0 < sub_828762A0 < sub_8286B7E0`).
  Timer names inside those functions identify them: `LtBvTree/StNarrowPhase` (`sub_8285D8D0`), `LthkBvAgent/Stchild`
  (`sub_82862E28`, reached through the game's symmetric wrapper `sub_825BEC90`), `LtGsk/StSepNormal` (`sub_82865848`).
  So: dynamic bodies with bounding-volume shapes against the landscape tree, convex-vs-triangle GSK. **[H]** The spikes are
  steps where many pairs lose their cached separation at once (objects of a streamed section added in bulk, a pile waking
  up); hitch #147 of run36 (64 ms) has a file read on another thread at the same time.
  Samples inside the Havok step during hitches, any thread (`work/anycount.pl`), run36 / run35: total 213 / 249; collide
  `sub_8286D470` 188 / 225; bvTree agent `sub_8285D8D0` 93 / 136; GSK core `sub_8287E970` 82 / 124; broadphase
  `sub_8286BBD0` 30 / 30; predictive agent `sub_82868FC0` 19 / 17; whole integrate `sub_82837988` 17 / 19; solver
  `sub_8284B5B0` 12 / 10; TOI `sub_8286A4B0` / `sub_8286C300` 0 / 0; `KeTlsGetValue` 9 / 7.
- **[V] Guest `free()` is slow.** run36: 46 main samples in 6 hitches inside `sub_82536420` (two hitches: 22 of 41 and 13 of
  25 samples), reached from `operator delete` `sub_82186190`. It walks a size-sorted free list linearly (loop at
  `loc_825365B8`) and is one of the functions left unoptimized in `Marathon.toml.in`. Mass destruction of objects → tens of
  ms. Allocation is `sub_82535B38`. Not a steady-state cost (absent from the run31 profile).
- **[V] Our own logging can block the main thread**: run36 hitch #1 — main waits 19 samples (~76 ms) on the stdio lock in
  `os::logger::Log` while the watchdog thread is inside `fprintf → fflush → fsFileWrite` (`stderr` is line-buffered to the
  SD card, `os/switch/logger_switch.cpp:22-23`). Rare (one per run), trivial to avoid.
- **[V] MOPP queries on the main thread** (`sub_828844E8` under `TtMopp` `sub_8285B6A8`, called from `sub_828C3CC0`) show up
  as one sample in 14-17 of 200 hitches: a steady ~3 % of main time, not a hitch cause.

---

## 2. Why 60 steps/s looked different

### What depends on the step length (code)

- **[V] Step loop** `sub_8286E310(sim, world, f1 = frame dt, f2 = step dt)`: `world+0x10 += f1`; while `world+0x18 < world+0x10`:
  maintenance (`world+0x5C → vtable[3]`), integrate `sub_82837988`, collide `sub_8286D470`; TOI events first if
  `sim+0x1C != 0` (`sub_8286A4B0`). A snap (`sim+0x0C` flag, default on) sets the frame time to the step time when they
  differ by < 1 % of a step — so mixing 1/120 and 1/60 steps cannot drift into 3/1-step frames.
- **[V] Integrate uses the real dt.** `sub_82837988` copies the step info to `world+0x170` and recomputes the solver's
  sub-step dt, inverse dt and both gravity increments (`gravity × dt`, `gravity × dt / iterations`) from it on every step.
  Gravity and damping inside Havok are therefore dt-correct.
- **[V] No game code runs per Havok step with its own notion of dt**: no `hkAction` subclass, no post-simulate/post-integrate
  listener class in RTTI; the only Havok callbacks the game implements are collision/phantom/broadphase-border listeners.
  The constant 1/120 at `0x820464AC` has exactly one reference (`sub_82587AA8`).
- **[V] The game's own "one step per frame" path exists**: `m_IsDynamicUpdateRate` → `stepDeltaTime(dt, dt)` (`sub_8282D908`).
  Upstream MarathonRecomp used it for > 120 FPS (PR #95 [S]) and then got reports of changed object behaviour (issues #96,
  #191 [S]) — but there the *game* dt changed too, which is not our case.

### Hypotheses, ranked

| # | Hypothesis | Status | Predicts |
|---|---|---|---|
| H1 | Perception: the heavy places no longer run at 57-80 % speed | fixed dt **[V]**, FPS numbers **[V]**, link to what the user saw **[H]** | no difference at equal 60 FPS |
| H2 | Larger step → deeper first penetration of fast bodies → stronger push-out; debris spawned overlapping separates with more energy | **[H]**, not derivable without Havok internals | difference only in collisions/piles, also at 60 FPS |
| H3 | Semi-implicit Euler error: a free-falling *Havok body* is ahead by `g·t·dt/2` (0.8 % at 1 s for 120 Hz, 1.7 % for 60 Hz) | **[V]** arithmetic, invisible | — |
| H4 | Per-contact game callbacks fire half as often | **[H]**, would make things weaker, not faster | opposite sign |
| H5 | Soft solver (8 iterations, tau 0.3, damp 0.9 = the "8 iterations soft" preset of `sub_82833088`) is softer per second at 60 Hz: stacks sink and wobble more | **[H]** (general solver property; [S] Havok blog on timestep-dependent tau/damping) | visible in stacks, not in flight speed |

### Minimal fix

There is no address to patch for H1. For H2/H5 there is no cheap exact fix either: the difference is the discretisation
itself, not a constant that assumes 1/120. What can be done cheaply:

1. **Decide H1 first (no code).** perf36, 1785 MHz, a light place that holds 60 FPS in both modes (city crates):
   `PhysicsStepRate = 0` vs `60`, same actions, phone video at 60 FPS; count frames of a jump and of a crate break.
   If the user wants an objective number: in the existing hook log the peak speed of bodies in the step after a break
   (needs the body velocity offset — not worth it before the video test).
2. **Adaptive rate instead of a fixed option** — `PhysicsStepRate = 1` ("auto"): keep the game's 1/120 while the frame fits,
   use 1/60 for a frame when the previous frames did not (`main > ~15 ms` or the 2-step physics cost above a threshold,
   with hysteresis of ~30 frames before going back). In light scenes behaviour is bit-for-bit the original. In heavy scenes
   the alternative to a slightly different step is the game running at 60-80 % speed, which is the larger behaviour change.
   Cost: ~20 lines in `physics_perf_switch.cpp` (the hook already replaces `f2`). Mixed steps are safe because of the snap
   above **[V]**; Havok accepts a varying dt **[H]** (one step of slightly wrong warm-starting at each switch).
3. If H2/H5 turn out visible and unwanted: `PhysicsStepRate = 0` stays the default and the work goes into making 120 Hz
   affordable (below).

### Cheaper 120 Hz instead of fewer steps

| Option | Evidence | Expected at 1326 | Risk | Verdict |
|---|---|---|---|---|
| Fast `KeTlsGetValue` | 4.4 % of physics busy time in run31 **[V, noisy]** | −0.4…0.6 ms of a 9-15 ms physics frame; a little on main too | none | do it |
| Hot-function layout, non-volatile stack access, PGO (§3) | **[H]** / **[S]** | −5…10 % of all guest code | none / low | do it, measure each |
| Native GSK (`sub_8287E970`, 900 PPC instructions, plus `sub_82ABA848`, `sub_8287D378`, `sub_8282CC60`) | 38-50 % of the step's samples during hitches, 37 % of the step in run31 **[V]** | −20…25 % of a long step if it becomes 2× faster **[H]** | bit-exactness of contacts; large | only after the timers confirm GSK share in heavy scenes |
| Solver 8 → 4 | solver = 9 % of step in run31, 4-6 % during hitches **[V]** | ≤ −5 % of step | stacks | not worth it now |
| Skip TOI | TOI functions: 0 samples in the run31 profile and in both hitch captures **[V]** | ~0 | tunnelling | drop from the plan |
| Discrete simulation (type 1, `sub_82838F20`) | exists **[V]**; does one step per call, no accumulator | unknown: removes predictive agents (`TtPredGskf3` path `sub_82868FC0`, 3.4 % of thread in run31) | tunnelling of fast bodies; needs two calls per frame | only if timers show predictive/TOI share |
| Multithreaded simulation (type 9) | exists **[V]** | up to −30…40 % of wall time with a second core **[H]** | high: game callbacks from two threads, per-thread Havok memory, only 3 cores | research after everything else |
| Moving the await past the task tree | tasks are game objects that query/modify the world **[H]** | would hide all of physics | high (world not readable during a step) | not without proof per task |

Most promising way to keep 120 Hz semantics where it matters: **adaptive rate** (2 above) + the compiler-level items.

---

## 3. Research: what others did

Sources were collected by a web-research subagent; I verified only what is marked **[V]** against the local tree.

- **XenonRecomp** (MIT) README: the big documented win is registers as C++ locals (`skip_lr`, `ctr_as_local`, `cr_as_local`,
  `non_volatile_as_local`, …; "several ms of frame time" in Unleashed Recompiled) [S]
  https://raw.githubusercontent.com/hedge-dev/XenonRecomp/main/README.md — **[V] already on** for the Switch build
  (`MarathonRecompLib/CMakeLists.txt:33-37`, `config/Marathon.toml.in:6-13`, generated code uses locals; 224 functions are
  excluded). Clang is the recommended compiler [S]; the Switch build uses GCC 16.1 **[V]** — a clang cross-build would be a
  large experiment, not a cheap one.
- **MarathonRecomp PR #95** "dynamic physics update rate above 120 FPS" and issues **#96 / #191** (object behaviour changes
  with the step) [S] https://github.com/sonicnext-dev/MarathonRecomp/pull/95 ,
  https://github.com/sonicnext-dev/MarathonRecomp/issues/96 . **[V]** no such patch is in this tree (`grep m_IsDynamicUpdateRate`
  finds only the header). MarathonRecomp and UnleashedRecomp are **GPL-3.0**: reference only.
- **Switch ports of recomps** (UnleashedRecomp-NX and N64 recomp ports; the latter GPL-3.0): published advice is only
  sys-clk overclock, lower resolution, MSAA off [S] https://www.gamebrew.org/wiki/Unleashed_Recompiled_Switch . Nobody
  documents CPU-side work — there is nothing to borrow.
- **PGO on devkitA64**: one issue thread describes GCC PGO for a Switch homebrew: `-fprofile-generate` → `.gcda` →
  `-fprofile-use`; libgcov value profiling touches `tpidr_el0`, so `-fno-profile-values`; default `-fprofile-use` grew hot
  code by 29 %; gains quoted for an unnamed project: +2.6…7.5 % FPS [S, secondhand]
  https://github.com/centollOS/SwitchWaker/issues/37 . haloce-nx ships a stored PGO profile with clang and ThinLTO
  (**AGPL-3.0**, reference only) [S] https://github.com/nx-mod/haloce-nx/blob/switch/docs/building.md .
  GCC options: `-fprofile-partial-training`, `-freorder-functions` (`.text.hot` / `.text.unlikely`) [S]
  https://gcc.gnu.org/onlinedocs/gcc/Optimize-Options.html . **[V]** locally: `libgcov.a`, `lto1`, `liblto_plugin` exist in
  devkitA64; `ld` is 2.46 and has `--section-ordering-file`.
- **AutoFDO for GCC** exists (`-fauto-profile`, google/autofdo is Apache-2.0) but needs branch records the A57 does not have;
  no recipe for a custom sample format [S] https://gcc.gnu.org/pipermail/gcc/2021-April/235895.html . Not for us.
- **Havok**: solver tau/damping are timestep dependent; newer versions have an explicit option to rescale them [S]
  https://www.havok.com/blog/how-havoks-constraint-solver-works-pgs-baumgarte/ . Nothing public was found on 3.x simulation
  types, thread tokens, the monitor stream format, deactivators or 4-vs-8 iterations; everything about those in this review
  comes from the binary.
- **Cortex-A57 limits**: 48-entry L1 instruction TLB, small BTB [S] https://chipsandcheese.com/p/cortex-a57-nintendo-switchs-cpu .
  **[V]** `.text` of perf36 is 31.6 MB; guest code spans 23.6 MB; the hot main-thread functions lie across 2 MB and the hot
  Havok ones across 6.4 MB. **[H]** with 4 KB code pages that is an iTLB and I-cache problem that layout can fix.

What applies here, in order of value for the effort:

1. **Order hot functions by our own sampling profile** (no PGO needed): `-ffunction-sections` is already on **[V]**
   (`build.ninja:6044`), so a script can turn `profile.bin` + ELF into a `--section-ordering-file` listing the ~500 hottest
   `.text.*` sections first. No behaviour risk. **[H]** 1-5 % on every thread.
2. **Non-volatile guest-stack accesses**: in the XenonRecomp generator emit a second macro family for loads/stores whose base
   register is r1 and define it without `volatile`. Risk: a guest spin loop on a flag that lives on a stack and contains no
   call (rare; shows up as a hang). **[H]** 1-4 %.
3. **PGO**, with `-fprofile-partial-training -fno-profile-values`, only for `MarathonRecompLib`; start with a ten-line test
   program that writes a `.gcda` to `sdmc:` via `__gcov_dump()`. **[S]** 3-7 %. High setup cost; after 1 and 2.
4. `-O3` on the generated code: one build, **[H]** 0-2 % (no inlining across the weak function boundary, volatile memory,
   nothing to vectorize). LTO: same reasons, plus link time — skip. `-frounding-math`: the generated code has no
   floating-point literals to fold, removing it buys nothing — drop from the plan. `-fPIC` → `-fPIE` /
   `-fno-semantic-interposition` for the host code: **[H]** ≤ 1 %, one build if curious.

---

## 4. Improved plan (ordered)

Figures are for 1326 MHz. "Heavy" = 100-240 active islands: today `main` 16-24 ms with 60 steps/s, 20-29 ms with 120.
Honest outlook: places with ~120 islands (main 16-18.5 ms) can reach 60 FPS with −2…3 ms; the worst places (230+ islands,
own 18.7 ms) need −36 % of main's own work and will likely stay at 50-55 FPS unless the number of active objects goes down.

| # | Step | Expected gain | Behaviour risk | Cost | How to measure |
|---|---|---|---|---|---|
| 0 | **Equal-FPS A/B of 60 vs 120 steps** (perf36, 1785 MHz, light place, video) | decides whether 60 can be the default: −3…8 ms of wait in heavy places is already measured (run35 → run36: wait 5-13 → 2-5, main 16-29 → 10-24) | — | user's 10 minutes, no build | frame counts in the video |
| 1 | **Measurement build (perf37), no behaviour change**: (a) timers around `sub_82837988` integrate, `sub_8286D470` collide, `sub_8286BBD0` broadphase, `sub_8286B7E0` narrowphase, `sub_8284B5B0` solver, `sub_8286A4B0` TOI — same pattern as the existing hook; for the slowest call of the window print the same split; (b) main phases: `sub_82581850`, `sub_82581D50`; (c) entities = Σ island `+0x40`, largest island, islands with `+0x0C != 0`; (d) CPU time per thread next to `step` in `jobs`; (e) draw calls per frame, `KeTlsGetValue` calls per frame; (f) hitch recorder: keep the 200 *longest* or skip hitches before the first level frame | none directly; replaces guesses in steps 3-8 | none | small (one file + 3 lines in `perf:`) | the new columns |
| 2 | **Fresh sampling profile of the main thread** in a heavy place (plan's step 1, unchanged) with perf37 | names the 3-5 functions for step 6 | none | user run | `crit.pl`, check `profile: N stacks written` |
| 3 | **`PhysicsStepRate` auto** (120 while it fits, 60 when it does not) | same as run36 in heavy places, zero change elsewhere | low; depends on step 0 | ~20 lines | `perf:` at 1326: FPS, steps per frame between 1 and 2 |
| 4 | **Cheap CPU-wide items, one per build**: (a) `KeTlsGetValue` as a plain `thread_local` array; (b) hot-function ordering file from `profile.bin`; (c) non-volatile r1-relative accesses | (a) −0.3…0.6 ms; (b) −0.3…1 ms **[H]**; (c) −0.3…1 ms **[H]** of a 20 ms frame | none; none; low | small; small script; small generator patch + full rebuild | `perf:` `main` and `physics` in the same places, both clocks |
| 5 | **Physics hitches**: act on step 1's split of the slowest call. If narrowphase after bulk adds: spread the adds or cap the step; if scheduling (CPU time ≪ wall time): priorities — today every game thread has priority 0x3B, raise main / physics / render above loaders | fewer 35-55 ms frames (now one in most 5 s windows) | low | unknown until measured | `slowest call`, `over 20 ms` |
| 6 | **Main's own work** by the profile of step 2 (plan's stage 3): scene-tree walkers `sub_82585A60`, `sub_82661AA0`, `sub_825F0358`, `sub_82594BA8`, `sub_82581EA8` were 26 % of main samples = ~38 % of its busy time in run31 (light scene) | −1…3 ms **[H]** (pointer chasing: native code alone will not halve it; first check for repeated walks per view — there are five culling threads) | low | medium | `main − wait` vs entities |
| 7 | **PGO** for the generated code | −0.5…1.3 ms **[S]** | none | high | as step 4 |
| 8 | **Loading hitches**: native heap for `sub_82535B38` / `sub_82536420` (and their size/realloc companions) on `o1heap` (MIT, already in the tree); perf line written without holding the stdio lock; then the plan's stage 4 list | removes 50-180 ms hitches at section/level changes | low-medium (every allocation in the game) | medium | `hitches.bin` classes |
| 9 | **Native GSK** (`sub_8287E970` and its leaves) if step 1 confirms GSK ≥ 30 % of the step outside hitches too | −15…25 % of the step **[H]** | medium | high | `physics` |
| 10 | Research only: multithreaded simulation type 9; discrete type 1 | unknown | high | high | — |

Removed or demoted relative to the current plan: solver 8 → 4 (≤ 5 % of step), TOI skip (no cost seen), "background threads
402EDFB0" (not shown to use CPU), `-frounding-math`, LTO, exact-vs-fast vmsum A/B (keep as a correctness check only),
overlap by moving `AwaitAll` (unsafe without proof), wake-up spinning in `atomic_wait.h` (waits are real work, not latency).
Core 3 stays as written (user's forwarder; helps scheduling hitches at best).

### Notes for whoever implements step 1

- Hooks work because callers use the weak `sub_X` symbol; `PPC_FUNC(sub_X)` + `__imp__sub_X` as in
  `os/switch/physics_perf_switch.cpp:20-47`. `sub_8284B5B0` runs once per island with constraints: two clock reads each are fine.
- Optional deeper view, Havok's own timers: the monitor stream is per thread; the two TLS slot indices are at
  `0x82D53298` (current pointer) and `0x82D5329C` (end pointer) (`lis -32043; addi 12948`, slots +4 / +8). A site writes
  `{name pointer, timestamp}` and advances by 12 bytes when current < end; list starts (`Lt…`) write a second name at +12
  and advance by 16 — check a few sites before trusting a parser. Timestamp is `__rdtsc()` of `ppc_context.h:1179`.
  Point both slots at a guest buffer before the step, aggregate by name pointer after it. Names seen in the step:
  `TtSimulate, LtIntegrate, StActions, StIntegrate, Ltsolver, TtCollide, LtBroadPhase, St3AxisSweep, StAddAgt,
  TtNarrowPhase, LtBvTree, LthkBvAgent, LtGsk, TtPredGskf3, LtTOI, StCheckDeact, TtPendingOps, TtPostSimulateCb`.
- Read the real world settings once at creation instead of guessing: `sub_825871E8` scales gravity (`cinfo+0x10`) and
  `cinfo+0x50` by `params[0]` and by the float at `0x82B7E390` (0.01 in the image, writable), so "collision tolerance 0.1"
  in the plan is the default, not necessarily the value in the game. Log `cinfo` on entry to `sub_8282F748`.

### Not checked

- Whether the perceived speed-up is H1 (needs the video test). Whether tasks under `sub_82581D50` touch the Havok world.
- What `sub_828C3CC0` (MOPP queries on the main thread) is. What the two `NoSyncThread` jobs do.
- The run31 profile is a light scene with 986 samples per thread; all shares derived from it carry ±1.5 % noise and may
  shift in heavy scenes (the solver share in particular).
- Monitor-stream entry sizes beyond the sites read (`sub_8286E310`, `sub_82837988`, `sub_8282DA50`).
- Page size of the NRO's code mapping (the iTLB argument assumes 4 KB).
- All web sources (subagent report); the PGO gain figures are secondhand.
