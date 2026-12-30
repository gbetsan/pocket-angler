# Perf simulation hot path (wave 4 / agent 2 of 2)

Branch `agent/perf-sim`, based on `dev` at `3bce850`.
Scope: `src/game/**` only (`line.c`, `fish.c`); no `src/render/**`,
`src/main.c`, `application.fam` or `emu/sim_main.c` changes; no API, symbol,
tunable or gameplay change; fixed 5 ms inner step and milli-unit fixed point
kept.

## What was slow

`game_update()` runs a fixed 5 ms step (up to 20 per frame). Every step calls
`line_update()` over the 12-node rope and `fish_update()` over 5 fish.

- `line_update()` dominates the host profile (gprof `-O2`, 2000-frame session:
  ~99% of self time, ~4.6 us/call; `fish_update` is < 0.1%).
- Its 16-pass rope constraint evaluates 11 segments per pass. Each segment
  calls `isqrt_u64(d2)`, which was a bit-by-bit square root starting at bit 62.
  Measured with gcov over a 2000-frame `bench` session: 2,408,822 calls and
  81,899,948 loop iterations (48,174,728 initial-bit scan + 33,725,220 main
  passes), ~34 iterations per call.
- On every 5 ms step `fish_update()` computed `lure_y = (lure_y_milli + 500) /
  1000` and the habitat mask even on menus / cast / fight / result, where the
  lure is not in the water. `fish_can_notice()` / `fish_keeps_interest()`
  recomputed the 3-habitat mask per fish, and `fish_bob_milli()` did a signed
  `% 2000` per fish per step.
- The constraint loop used 64-bit differences and 64-bit division for values
  that are bounded by the playfield: node coordinates are clamped to
  0..127000 milli-px, so `ex`, `ey`, `ratio`, `fx` and `fy` fit in `int32_t`.

## What changed

`src/game/line.c`

- `isqrt_u32()` (line 21): exact 32-bit Newton square root seeded from the bit
  length (`__builtin_clz`), with a downward correction loop. All rope segment
  distances fit in 32 bits (max segment ~135000 milli-px); `isqrt_u64()` now
  dispatches to it for `n <= 0xFFFFFFFF` (line 34-35) and starts the rare
  64-bit bit-loop at the highest even bit using `__builtin_clzll` (line 37).
- `line_update()` constraint loop (lines 149-184): hoisted `seg2`; `ex`/`ey`
  and the `ratio` / `fx` / `fy` arithmetic use `int32_t` (same exact integer
  results, values proven to fit); `d2` remains 64-bit. `corrected` is only set
  when a correction actually moved a node (line 182), so a pass that rounds to
  zero can terminate the relaxation early.
- No change to the iteration count, ordering, pinning or endpoint handling.

`src/game/fish.c`

- `fish_bob_milli()` (line 29): `bob_phase` is maintained in `[0, 2000)` while
  swimming; skip the `% 2000` with a fallback for out-of-range input.
- `fish_can_notice()` / `fish_keeps_interest()` (lines 238-263) take a
  precomputed `zone_bits` habitat mask instead of calling `lure_zone_bits()`
  per fish.
- `fish_update()` (lines 276-...): computes `lure_y` and `zone_bits` only
  when `lure_in_water`, and scans for `has_focus` only when `lure_ready`.
  Screen, nibble/bite/focus logic and RNG call order are unchanged.

## Equivalence proof

Harness: `tools/perf-game-trace.c`. It drives
title -> mode -> dock -> cast -> wait (down/nibble/bite/spook/early retrieve)
-> fight (hold/release/Down, catch/snap/slack) -> result -> retrieve -> summary
for seeds 1..20 at dt = 16 ms and 33 ms, and after every `game_update()` hashes
the complete `GameState` bytes (`sizeof(GameState)`) plus 18 accessor values
(`game_snap_at`, sweet spots/x, lure pos, power, tension, distance, cast
number, prices, species/rarity names, mode count).

Built with the same harness source against:
- BASE: `/home/hermes/pocket-angler/src/game/*.c` (same `3bce850`)
- BRANCH: `/home/hermes/worktrees/pa-perf-sim/src/game/*.c`

Result: **every per-seed hash is identical** at both dt values.
- 10,000 frames per trace, 40 traces: identical; combined
  `ff7fa1dfa477ec7d` for both base and branch.
- 4,000 frames per trace: identical; combined `761fab553bbee8b0`.

Headless PBM (600 frames, seeds 1..5, `--headless 600 --seed N --dump-pbm`)
is byte-identical to base (`cmp` clean); sha256:
`69a95d74...` (1), `90c8a169...` (2), `436b3d3a...` (3), `00bc0087...` (4),
`5d4340a0...` (5). Base ink counts for 600 frames are 989/993/933/1012/1002;
the 985 figure in the task matches the 60-frame `make smoke` (seed 1), which
still reports 985. The branch matches base in both cases.

The work counters are identical because behavior/RNG order is identical:
200,100 `game_update` calls, 1,320,660 `fish_update` and `line_update` calls,
19,705 `rng_next` calls in the 200k-frame benchmark (base == branch).

## Measurements

Host: AMD EPYC Processor (6 vCPU), Linux 6.8.0-155-generic x86_64,
clang 18.1.3. Flags: `-std=c11 -O2 -g -Wall -Wextra`. The benchmark binary is
also linked with `-DPERF_WRAP -Wl,--wrap=...` for the call counters.
`tools/perf-game-trace.c bench 200000` = 200,000 frames at 33 ms dt
(1,320,660 simulated 5 ms steps); 7 interleaved runs, pinned with
`taskset -c 0`.

| Metric | Base | Branch | Change |
|---|---:|---:|---:|
| host wall time, median of 7 | 7.68 s | 5.35 s | 1.43x |
| host wall time, min of 7 | 7.57 s | 5.04 s | 1.50x |
| host CPU time, median of 7 | 7.68 s | 5.35 s | 1.43x |
| ns / simulated frame (median) | 38,400 | 26,800 | -30% |
| `sizeof(GameState)` | 680 | 680 | 0 |

`-fstack-usage` (bytes, host `-O2`):

| Function | Base | Branch |
|---|---:|---:|
| `line_update` | 88 | 88 |
| `fish_update` | 136 | 120 |
| `game_update` | 24 | 24 |
| `fight_update` | 56 | 56 |

`-fstack-usage` (ARM Cortex-M4, `-mcpu=cortex-m4 -mthumb -mfloat-abi=soft -Os`):

| Function | Base | Branch |
|---|---:|---:|
| `line_update` | 104 | 88 |
| `fish_update` | 64 | 72 |
| `isqrt_u64` | 20 | 20 |
| `game_update` | 8 | 8 |

Deterministic work proxy (gcov, 2000-frame `bench` session):

| Proxy | Base | Branch |
|---|---:|---:|
| `isqrt_u64` calls | 2,408,822 | 2,408,724 |
| `isqrt` bit-loop iterations | 81,899,948 | 0 |
| Newton steps (3 per 32-bit call) | 0 | 7,226,172 |
| downward sqrt corrections | 0 | 711,074 |
| constraint segment iterations | 220,771 | 220,694 |
| `fish_update` calls | 13,860 | 13,860 |

The 3 Newton steps include the first step that the compiler folds to a shift
because the initial guess is a power of two; the actual runtime divisions per
32-bit `isqrt` are two hardware `udiv`s plus the exact correction.

## Gates

All run in `/home/hermes/worktrees/pa-perf-sim`:

- `make -s -C emu sim && make -s -C emu smoke`
  - `smoke OK: 60 headless frames rendered; build/smoke.pbm 1034 bytes`
  - `985 ink pixels`.
- Headless 600-frame PBMs, seeds 1..5: byte-identical to base (hashes above).
- `ufbt` on a clean `UFBT_HOME` symlinked to the toolchain: **18 `CC` lines**
  = `find src -name '*.c' | wc -l` (18); `dist/pocket_angler.fap` built;
  `APPCHK ... Target: 7, API: 88.2`.
- `clang -std=c11 -Wall -Wextra -Werror -fsyntax-only` for every `src/**/*.c`
  with `-Isrc -Isrc/game -Isrc/render -Itools/device-mock -Iemu/include`
  (the mock/SDK include paths are needed for `main.c` / `furi.h` and
  `gui/canvas.h`).
- `sh tools/device-furi-sim.sh`: current build `CAUGHT` (`exit=0`);
  `current --queue`: `dropped=0` (`exit=0`).

## Risks / deferred

- `line_update` is still the dominant cost: the relaxation always runs its 16
  passes when the rope is loaded (the early exit only fires on the occasional
  zero-rounding pass). Reducing the pass count or changing the relaxation
  would change rope positions, so it was left untouched.
- `fish_update` stack usage rose 8 bytes on ARM (64 -> 72) after hoisting the
  habitat mask and lazy `lure_y`; well within the 4 KiB app stack. Host stack
  usage fell (136 -> 120).
- Save serialization/parsing (`save.c`) and the `crc16_ccitt` loop are only
  used at save points, not in the per-step hot path; left unchanged.
- `sizeof(GameState)` (680 bytes) was not reduced; the harness hashes the
  complete struct and no layout/API change was desired.
- `isqrt_u64` still has a 64-bit bit-loop fallback for spans above 2^32; it is
  not hit by the rope workload in the benchmark (all calls took the 32-bit
  path) but is kept for exactness on larger inputs.
