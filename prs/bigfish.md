# Big fish: rare large sprites + a landable big fish that feels big (agent/bigfish)

Branch `agent/bigfish` from `dev` `1e6e502`. Scope: make the hand-drawn large
fish sprites the top tail of each species range (rare), make a big fish heavier
to fight, and celebrate it on landing. No change to the save format, the
species table types, cast/line physics, or the sprite generator.

## Rule

* **Size class** (`game_fish_is_large(species, cm)` in `src/game/data.c`,
  declared in `game.h`, mirrored by `fish_is_large()` in `scene.c`):

  `large` iff `cm >= min_cm + ceil((max_cm - min_cm) * 68 / 100)` (`FISH_LARGE_CUT_PCT 68`).

  The render side (fight sprite, population sprite, "got away" fish, card/log
  uses), the hook scaling and `result_big` all call the same predicate, so the
  sprite class and the gameplay/sfx/card class cannot drift.

* **Spawn roll** (`fish.c`, `fish_spawn` only): `cm = min + min(r1, r2)` with
  two uniform draws over `[0, max-min]`. Small/mid fish dominate; the top tail
  is doubly unlikely. `min_cm`/`max_cm` remain the true bounds.

Large thresholds per species: MINNOW >=12 (12-14), PERCH >=25 (25-30),
BREAM >=38 (38-46), PIKE >=75 (75-92), CATFISH >=108 (108-130),
GOLDEN CARP >=58 (58-70).

## Distribution (`tools/bigfish-check.c`, >=20k spawns/species)

```
species        spawns   new_cm  old_cm  new_large%  old_large%
MINNOW         386407    7.85    9.50       8.967%     50.037%
PERCH          716997   17.85   21.00      10.053%     52.620%
BREAM          329795   28.50   32.99      11.117%     51.821%
PIKE           681399   55.83   64.99      10.657%     50.862%
CATFISH        183397   83.23   94.97      10.610%     50.701%
GOLDEN CARP     20000   43.28   50.00      10.085%     51.105%
OVERALL       2317995                     10.245%     51.394%
```

Old = uniform cm + upper-half threshold (measured baseline: 51.4% large).
New large share is **10.25% overall** (per species 8.97-11.12%). Applying the
old upper-half rule to the new skewed sample would call 25-28% large, i.e. the
two changes together are what make the large frames rare in both sprite and cm.

## Economy (coins/catch)

Spawn-weighted (theoretical, no perfect-cast factor, old base prices for
"before", current base + 25% big bonus for "after"):

```
before (uniform cm, no big bonus) : 96.450 coins/catch
after  (skewed cm + 25% big bonus): 92.396 coins/catch   (-4.20%)
```

Scripted 120-trip set (same policy as `tools/verify-autoplay.c`, 720 catches):

```
frame=16ms  before 25458 coins (35.36/catch)  ->  after 36.26/catch
frame=33ms  before 27026 coins (37.54/catch)  ->  after 36.78/catch
```

Compensation is data-only (`src/game/data.c` base_price, cm_mult untouched):
MINNOW 5->8, PERCH 5->9, BREAM 5->8, PIKE 15->22, CATFISH 40->48,
GOLDEN CARP 150->170. `min_cm`/`max_cm`, burst fields and rarity weights are
unchanged. Save v2 (68 bytes) is untouched.

## Big-fish feel

* `hook_fish` (fight.c): big fish get `burst_strength * (125 + tail*10/100) / 100`
  = **+25% to +35%**, scaled by how far into the top tail the cm sits, plus
  **+1 run** (`bursts_total`). Top-cm values: 420->567 (MINNOW), 520->702
  (PERCH), 480->648 (BREAM), 800->1080 (PIKE), 560->756 (CATFISH), 680->918
  (GOLDEN CARP); bursts +1 for every species (2->3, 3->4, 3->4, 3->4, 5->6,
  4->5).
* Hook cue: `GameSfxSpecial` instead of `GameSfxHook` for big fish.
* `land_fish`: big value gets **+25% coins** (`*125/100`) and **+150 trip
  score**; sets `state->result_big`. `lose_fish` clears `result_big`.
* Catch card (`menus.c`): title becomes `BIG ONE!` (still sized to fit beside
  the NEW!/BEST! chip); log detail shows `LARGE` as the chip (title carries
  `CAUGHT xN`) when the species personal best is in the large class.
* Card/log screens were rendered and inspected: `BIG ONE! + BEST!`,
  `BIG ONE! + NEW!`, `CAUGHT x12 + LARGE`, `CAUGHT x1234 + LARGE` and normal
  `FISH LOG + CAUGHT x12` all fit the 124 px band without clipping/overlap.

Catchability (`tools/bigfish-check.c`, top-cm big fish per species, human-like
hold-below-520/release-on-run policy, unupgraded rod/line):

```
frame=16ms: 48/48 big fish landed (0 stuck)   avg 13.4-18.8 s
frame=33ms: 48/48 big fish landed (0 stuck)   avg 13.5-19.0 s
total big fish landed: 96/96
```

Min-cm vs max-cm fight length at 16 ms: each species lands 4/4; max-cm is
~0.5-1.9 s longer (e.g. CATFISH 18.7 s -> 18.8 s, BREAM 15.6 s -> 16.8 s,
GOLDEN CARP 15.7 s -> 16.7 s).

## Proof / checks (`tools/bigfish-check.c`)

* (a) >=20k spawns/species table above.
* (b) economy above; (b2) scripted trips.
* (c) fight deltas + catchability above.
* (d) all 223 species/cm values: `result_big` == `game_fish_is_large`, 0 flag/cue
  mismatches, 0 coin mismatches (72 large cm values); a big fish snap clears
  `result_big`.
* (e) `SAVE_VERSION=2`, `SAVE_BYTES=68`, serialize == 68 bytes, PANG/version 2,
  full round-trip OK; `sizeof(SaveData)=52`, `sizeof(SpeciesInfo)=32` unchanged.

## Gates (worktree `/home/hermes/worktrees/pa-bigfish`)

* `make -s -C emu clean; make -s -C emu sim; make -s -C emu smoke`:
  1525 ink px, 1034 B (unchanged: the 60-frame smoke is the title screen and
  does not visit fight/card/log screens). `make -s -C emu barcheck`: OK.
* `tools/verify-autoplay.c` (16/33 ms x hold 450/700, 200 seeds): all 1200/1200
  catches, 0 nohook/stuck.
* `sh tools/device-furi-sim.sh`: prefix/current CAUGHT, `--queue` dropped=0.
* `sh tools/device-furi-fw.sh`: prefix/current CAUGHT (result=0, screen=10).
* `ufbt`: 16 sources compiled (CC lines; `sprites.c` cached on the second
  build), `dist/pocket_angler.fap` built, APPCHK Target 7 API 88.2.
* per-file `clang -Wall -Wextra -Werror -fsyntax-only`: clean; `node --check
  emu/dev.mjs`: OK; `python3 tools/gen_sprites.py`: no diff.

## Files touched

`src/game/fish.c` (spawn cm roll only), `src/game/fight.c` (hook scaling, hook
sfx, land bonus/flags), `src/game/data.c` (predicate + base_price tuning),
`src/game/game.h` (`FISH_LARGE_CUT_PCT`, `game_fish_is_large`, delimited
`result_big` block after `result_perfect`), `src/render/scene.c`
(`fish_is_large` delegates), `src/render/menus.c` (catch-band title + log chip
only), `README.md` (big-fish note + harness row), `tools/bigfish-check.c`,
`prs/bigfish.md`.

## Risks / notes for merge

* `fish.c`: only the cm-roll block in `fish_spawn` is touched; jigging's
  interest/notice edits merge cleanly. Expect RNG-sequence shifts (the roll
  now draws twice) — replay/autoplay plants are seed-based, not hashed.
* `game.h`: one new member (`result_big`) in a delimited block after
  `result_perfect`, plus two declarations; no reorder/rename.
* `menus.c`: band edits are inside `draw_catch_band` (log branch + catch-branch
  title/chip); should be hand-merged with bounty's menus work.
* Economy is compensated by base_price bumps; upgrade prices are unchanged, so
  the shop is slightly cheaper in real terms (intended, small).
* `result_big` is a derived flag; anything setting `result_*` outside
  `land_fish`/`lose_fish` must keep it consistent (currently only those two).
