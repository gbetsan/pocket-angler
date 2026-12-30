# Fight feel: per-fish pull + distance-scaled fights

## Problem

Every fish started at `distance = 1000`, had the same 300/s (230/s tired) hold
tension rate, the same 140 + 25/rod reel speed and the same run line-strip
rates. Only burst strength (and one extra run for the ~10 % large class)
differed, so a 14 cm MINNOW and a big PIKE fought almost the same fight, a
near-shallow hook felt like a far-deep one, and on rod L3 + line L3 a
continuous hold could never land even a small fish (it snapped after ~2 s
while the fish needed 5.3 s to come in).

Measured on base `5328d60` with the new `tools/fight-feel-check.c` (same
harness, compiled with `-DFIGHT_FEEL_BASE`):

* continuous hold on L3 landed **0 %** of MINNOW / low-range PERCH / low-range
  BREAM (100 % snapped);
* pulse-policy mean fight times were flat: MINNOW 9.3 s, PERCH 10.1 s,
  BREAM 11.7 s, PIKE 10.0 s, CATFISH 11.7 s, CARP 11.7 s (L3);
* every fish started at distance 1000 (near vs far ratio 1.00x).

## Model

### 1. Per-fish pull (`power`)

`SpeciesInfo` gains `uint8_t power_pct` (typical pull at mid-size). In
`hook_fish`:

```
size_frac = (cm - min_cm) * 100 / (max_cm - min_cm)      // 0..100
power     = power_pct * (75 + 50 * size_frac / 100) / 100 // 75 %..125 %
```

`power` is stored in `GameState.fish_power_pct` (new field right after
`bursts_total`, in a delimited fight-feel block; 0 in hand-built states is
treated as 100). It drives:

| Fight quantity | Old | New |
|---|---|---|
| Calm hold tension rate | 300/s | `300 * power / 100` |
| Tired hold tension rate | 230/s | `230 * power / 100` |
| Burst strength (species) | `burst_strength` | `burst_strength * power / 100` |
| Reel speed (calm hold) | `140 + 25*(rod-1)` | `(140 + 25*(rod-1)) * 140 / (60 + power)` |
| Run free line-strip | 90/s | `90 * clamp(power,25,250) / 100` |
| Run hold pull | `60 + burst/10` | `(60 + burst_strength/10) * clamp(power,25,250) / 100` |
| Down give-line | 80/s | `80 * clamp(power,25,250) / 100` |

The existing large-class bonus (+25..35 % burst strength scaled into the top
tail, +1 run) is kept **on top** of the per-fish power (documented in the code
and README); `result_big`, the +25 % coins and +150 score are untouched, as is
the species burst pattern (period / length / strength shape).

Species table (`src/game/data.c`; economy columns unchanged):

| Species | period | burst_len | strength | tire | min..max cm | power_pct |
|---|---|---|---|---|---|---|
| MINNOW | 1050 | 340 | 380 | 2 | 5..14 | 30 |
| PERCH | 1500 | 450 | 480 | 3 | 12..30 | 46 |
| BREAM | 1900 | 1000 | 460 | 3 | 20..46 | 42 |
| PIKE | 1300 | 450 | 800 | 3 | 38..92 | 95 |
| CATFISH | 2300 | 1100 | 560 | 5 | 60..130 | 88 |
| GOLDEN CARP | 1600 | 800 | 680 | 4 | 30..70 | 92 |

(The suggested 45/70/75/110/125/115 "typical" values put a bottom-third
PERCH/BREAM and a top-size MINNOW over the snap line on a continuous hold
from a mid cast; after measuring they were lowered to the values above.
CATFISH keeps the longest fight through its 5 long bursts even with a lower
pull than PIKE.)

### 2. Distance-scaled start

`hook_fish` no longer forces `distance = 1000`; it starts from the cast:

```
rel_x = clamp(fight_x - rod_tip_x, 0, 100)          // 10..70 px typical
start = clamp(400 + rel_x * 7 + depth * 2, 400, 1000)
```

Near-shallow small cast ~550–650, mid ~750–850, far-deep ~900–1000. Run and
Down line-out still push the distance up to the 1000 clamp; `game_distance`
stays 0..1000. No renderer change was needed: `draw_fight` interpolates the
fish from the rod tip to the hook spot by `distance/1000`, so a shorter start
just draws the fish closer to the boat (still inside the water; at `d=0` it is
the existing landing position). When the hook is hooked the fish visually
starts closer to the boat than the old 1000 start — the accepted trade-off
noted in the brief.

Unchanged: snap threshold `900 + 30*(line-1)`, `SNAP_HOLD_MS 350`,
`SLACK_TENSION 120`, `SLACK_MS 1500`, telegraph `THRASH_WARN_MS 400`, Down
give-line override, tired (`bursts_left == 0`) behaviour, deterministic
integer math and the same `jittered()` rng draw sequence (no new draws).

## Before / after (base `5328d60` vs this branch)

Harness: `tools/fight-feel-check.c` (host only), pulse policy = hold while
calm and tension < 520, release while bursting; threshold 520 same for both
trees.

### Continuous hold on rod L3 + line L3 (near + mid hook spots)

| Fish | Base landed | After landed | After by frame (16 / 33 ms) |
|---|---|---|---|
| MINNOW 5..14 cm, all sizes | 0/1200 (0 %) | 1200/1200 (100 %) | 100 % / 100 % |
| PERCH bottom third (12..18) | 0/840 (0 %) | 840/840 (100 %) | 100 % / 100 % |
| BREAM bottom third (20..28) | 0/1080 (0 %) | 1080/1080 (100 %) | 100 % / 100 % |

All base failures were `ResultSnap`; after there were 0 snap / 0 slack / 0 stuck.

### Per-species fight times, L3 (pulse, threshold 520, spot mid)

| Species | Base mean s | After mean s | After min..max s |
|---|---|---|---|
| MINNOW | 9.31 | 3.13 | 2.6..3.3 |
| PERCH | 10.09 | 3.86 | 3.2..4.6 |
| BREAM | 11.74 | 4.08 | 3.6..4.5 |
| PIKE | 10.01 | 8.42 | 6.3..10.9 |
| CATFISH | 11.72 | 8.77 | 5.9..11.8 |
| GOLDEN CARP | 11.69 | 9.61 | 6.3..13.3 |

L1 means (after): MINNOW 4.19 s, PERCH 5.45 s, BREAM 6.01 s, PIKE 11.74 s,
CATFISH 14.50 s, GOLDEN CARP 13.48 s (common 3–7 s, rare/big 8–15 s; L3 is
faster). 33 ms means are within 0.1 s of the 16 ms column in every row.

### Same species, top-tail cm vs bottom-quartile cm (L3, spot mid)

| Species | cm | power | calm hold/s | tired hold/s | reel px/s | burst str | bursts | mean s |
|---|---|---|---|---|---|---|---|---|
| MINNOW | 7 → 14 | 25 → 37 | 75 → 111 | 57 → 85 | 312 → 274 | 95 → 189 | 2 → 3 | 3.09 → 3.45 |
| PERCH | 16 → 30 | 39 → 57 | 117 → 171 | 89 → 131 | 268 → 227 | 187 → 368 | 3 → 4 | 3.32 → 4.61 |
| BREAM | 26 → 46 | 36 → 52 | 108 → 156 | 82 → 119 | 277 → 237 | 165 → 322 | 3 → 4 | 3.82 → 4.66 |
| PIKE | 51 → 92 | 82 → 118 | 246 → 354 | 188 → 271 | 187 → 149 | 656 → 1274 | 3 → 4 | 6.68 → 11.55 |
| CATFISH | 77 → 130 | 76 → 110 | 228 → 330 | 174 → 253 | 195 → 156 | 425 → 831 | 5 → 6 | 7.26 → 13.09 |
| GOLDEN CARP | 40 → 70 | 80 → 115 | 240 → 345 | 184 → 264 | 190 → 152 | 544 → 1055 | 4 → 5 | 7.79 → 13.82 |

Base for the same rows was flat: hold/s 300, tired/s 230, reel 190 px/s for
every species/size (burst strength only changed in the large class).

### Far-deep vs near-shallow, PERCH mid cm (L3, pulse)

| Spot | start distance | mean s | base mean s |
|---|---|---|---|
| near-shallow (rel_x 20, depth 32) | 604 | 3.02 | 9.93 (start 1000) |
| far-deep (rel_x 60, depth 51) | 922 | 4.85 | 9.93 (start 1000) |
| ratio | — | **1.61x** | 1.00x |

## Acceptance results

* **(a)** Continuous hold on L3: 100 % small-fish landings at both 16 and
  33 ms — MINNOW every cm (600+600 casts), PERCH bottom third (420+420),
  BREAM bottom third (540+540); 0 snap/slack/stuck.
* **(b)** Top-tail PIKE (92 cm) and CATFISH (130 cm) on L3: continuous hold
  lands 0/8 for both (snaps); pulse policy lands 8/8. Pulse times 11.6 s /
  13.0 s vs MINNOW top-size 3.48 s (3.3x / 3.7x).
* **(c)** See the size table: top tail vs bottom quartile differs in hold
  rate, burst strength, reel speed and duration (e.g. PIKE 6.7 s → 11.6 s,
  CATFISH 7.3 s → 13.1 s).
* **(d)** Far-deep 922 vs near-shallow 604 (same PERCH): 4.85 s vs 3.02 s =
  1.61x (target ≥ 1.3x).
* **(e)** Pulse sweep: every species/size 12/12 at L1 and L3, 16 and 33 ms;
  0 stuck (288 fights); times as in the per-species table.
* **(f)** easy-first (`bursts_total = 0`, L1): continuous hold lands 12/12 for
  MINNOW/PERCH/BREAM at 3.3–4.0 s (base: 0/12, all snapped), pulse 12/12.

## Harness / tool updates

* New `tools/fight-feel-check.c`: builds a FishBite at a chosen world hook
  spot (`rel_x`, `depth`), calls `hook_fish`, then drives `game_update` with
  the real screen transitions. Sections (a)–(f) above; compiles against the
  base tree with `-DFIGHT_FEEL_BASE` (the only new-field read is guarded).
  It measures hold/reel rates empirically by holding a no-burst fish for
  320 ms, so the numbers are comparable across both trees.
* `tools/verify-autoplay.c`, `tools/bigfish-check.c`, `tools/bounty-check.c`,
  `tools/device-furi-sim.c`, `tools/device-furi-fw.c`: **no policy changes
  needed** — the existing `!bursting && tension < 520` policy still lands
  everything (see gates). `bigfish-check` still reports 96/96 big fish landed.

## Gates run

* `make -s -C emu clean && make -s -C emu sim && make -s -C emu smoke`:
  title smoke unchanged 1525 ink px / 1034 bytes.
* `make -s -C emu barcheck`: OK (14 states).
* `/home/hermes/pocket-angler/.venv/bin/ufbt`: 17 CC (.c count 17), FAP built,
  APPCHK Target 7 API 88.2.
* `sh tools/device-furi-sim.sh`, `sh tools/device-furi-fw.sh`: CAUGHT both.
* `verify-autoplay 200 33 450 0` and `verify-autoplay 200 16 450 0`:
  1200/1200 catches per trip sweep, 0 nohook/stuck.
* `bigfish-check`: 96/96 top-cm big fish landed, flags/bonus checks 0
  mismatches, save 68 B round-trip OK.
* `bounty-check`, `jig-check`, `map-boat-check`, `hunt-core-checks`: pass.
* Per-file `clang -std=c11 -Wall -Wextra -Werror -fsyntax-only` on all
  `src/**/*.c` except `src/main.c` (needs furi headers; checked by ufbt).
* ASan+UBSan build of `fight-feel-check` (sections 2 and 5) and
  `verify-autoplay`: clean.
* `node --check emu/dev.mjs`: OK.

## Risks / notes

* Near/far start distance changes the fight's feel globally. A near-shallow
  hook is now a shorter fight for every species; far casts are a little
  longer than before for big fish (start < 1000 only reduces the old 1000
  baseline, so nothing is longer than base).
* The draw interpolation means the hooked fish visually snaps from the lure
  spot to `start/1000` of the way back to the boat on the first fight frame.
  The brief accepted starting closer to the boat; no water/HUD clipping was
  observed at the minimum start (444) and no render change was needed.
* Power values are lower than the brief's suggested "typical" numbers for the
  small species because the suggested values made the acceptance one-go hold
  impossible for bottom-third PERCH/BREAM and top-size MINNOW. Species feel
  is preserved by the burst pattern (MINNOW jittery short, PERCH runner,
  BREAM slow diver, PIKE sharp, CATFISH long, CARP heavy) plus the size
  scaling.
* `SpeciesInfo` shape changed (new trailing byte) — safe, it is a static
  table, not persisted; `SaveData` / save format untouched.
* A hand-built `GameState` with `fish_power_pct == 0` (tests) falls back to
  100, so old unit checks stay meaningful.
