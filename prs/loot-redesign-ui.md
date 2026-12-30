# Loot redesign UI: trinket rarity card, suppressed catch FOUND, random seabed snags, collection rarity

Branch `agent/loot2-ui`, based on `dev` @ `a3f44f8`. Worktree
`/home/hermes/worktrees/pa-loot2-ui`.

This is the **UI half** of the loot redesign, built in parallel with the logic
branch. All render work is in `src/render/**` + the render harness; the logic
contract (`ResultTrinket`, `result_trinket` / `result_trinket_new`,
`TRINKETS[id].rarity`, `loot_snag_present` / `loot_snag_x`) is coded against
directly.

## Files

| File | Change |
|---|---|
| `src/render/menus.c` | `ResultTrinket` dispatch + `draw_trinket_card` (rarity frame, band + NEW! chip, halo, 14x14 icon, legendary stars, rarity label + tier pips, name, effect line); catch card suppresses `FOUND:` for `LootTrinket`; trinket collection rows get boxed R/L tier badges |
| `src/render/trinket_art.h` | new: 8 hand-coded 14x14 3-level ASCII trinket icons (compass, spoon, anchor, feather, glass float, penny, blood hook, tooth) |
| `src/render/scene.c` | `draw_snags` iterates `loot_snag_present` / `loot_snag_x` (random per-save placement, culled off-screen, hauled id skipped) |
| `src/render/play.c` | sparkle-over-snag check `snag_under_lure()` walks present snags with the same 6 px / row-47..51 hit rule; haul-at-lure unchanged (`snag_hooked - 1`) |
| `src/render/render.h` | updated `draw_snags` comment |
| `tools/loot-ui-render.c` | fixtures moved to the new placement API + new frames; per-frame ink, right-edge clip guard and row-57 guard |
| `README.md` | trinket rarity card, random seabed loot / crates not every game, collection rarity badges, harness row |
| `src/game/game.h`, `src/game/loot.h`, `src/game/loot.c` | **TEMPORARY SHIM ONLY** (clearly marked `LOOT2-UI TEMPORARY SHIM`): `ResultTrinket`, `result_trinket` / `result_trinket_new`, `TrinketInfo.rarity` + table values, `loot_snag_present` / `loot_snag_x` stub. Replaced at merge by the logic branch. |

## Trinket rarity card (`ResultTrinket`)

Same visual family as the fish catch card, calm 1-bit, no coins:

- **Frame**: `draw_catch_frame(rarity, now_ms)` — RARE gets the double frame
  with 2 px gutter and corner dots; LEGENDARY gets the double frame plus the
  creeping diagonal hatch in the gutter. (Common/Uncommon fall back to the fish
  frame patterns if a future trinket uses them.)
- **Top band** rows 2..13: black band, `TRINKET!` in `FontPrimary` white; when
  `result_trinket_new`, a white `NEW!` chip with the `SPR_BADGE_NEW` badge
  wipes into the right end (same construction as the catch card chips, final
  position static so no animation state is needed).
- **Left plate**: 14x14 icon at x 13..26, rows 28..41, drawn with a 1 px white
  outline (`draw_spr3(..., outline=true)`) over a radial `draw_bayer_halo`
  centred (20,35): RARE r=16/s=10, LEGENDARY r=18..20/s=11 (150 ms breathe).
  LEGENDARY adds four `SPR_STAR` corner stars at (5,22)/(30,22)/(5,42)/(30,42)
  in 7x7 white notch diamonds — positions chosen above row 48 so the effect
  line never touches them.
- **Right column**: rarity label `game_rarity_name(rarity)` in `FontSecondary`
  at x=40 baseline 27, followed by tier pips (`rarity + 1`, capped 4) as
  `SPR_STAR` at y=21; trinket name `TRINKETS[id].name` in `FontPrimary` at
  x=40 baseline 40.
- **Effect line**: `TRINKETS[id].desc` in the 3x5 font, centred on the whole
  card at y=52 (rows 52..56), inside the double frame whose inner bottom edge
  is row 61. Rows 57..60 stay empty (row-57 keep-clear guard).
- **No coins**: no coin glyph, no `+N` receipt, no `FOUND:` line.

Icon orientation: `TRINKET_ART[id]` rows are `#` ink / `-` white detail /
`.` clear, 14 rows x 14 cols, indexed by `TrinketId`.

## Catch card / snag card

- **Catch card**: when `result_drop.kind == LootTrinket` the bottom `FOUND:`
  line is suppressed (rows 57..61 stay blank); the trinket card follows on OK.
  Lure / bait / non-trinket drops keep `FOUND: …` at y=57 exactly as before.
- **SNAGGED! card** (`ResultLoot`): unchanged — coins, flavour line at y=52,
  non-trinket crate bonus line at y=58 (row 57 clear). A crate trinket is
  `ResultTrinket` (logic sets it directly); its card shows the trinket only
  and no coins.

## Seabed snags

- `draw_snags()` loops `0..SnagCount-1`: skip `snag_hooked == id + 1` (drawn at
  the lure by `play.c`), skip `!loot_snag_present(state, id)`, draw the existing
  sprite at `loot_snag_x(state, id) - cam` on the seabed, cull when the sprite
  straddles the screen edge.
- `play.c` sparkle: `snag_under_lure()` requires `SNAG_MIN_LURE_Y (47) <=
  lure_y <= LURE_Y_MAX (51)` and `|lure_x - loot_snag_x| <= 6` over present
  snags — the same geometry as `loot_snag_at`, but walked over
  `loot_snag_present` / `loot_snag_x`. Hauled snag still drawn at the lure via
  `snag_hooked - 1`; the logic clears `snag_hooked` at resolve, when the
  `snags_mask` bit also hides the seabed object.

## Collection rarity

TRINKETS page (2 columns x 4 rows, 3x5 font): each row has a 7x7 boxed tier
badge to the left of the name — white `R`/`L` on black for owned, empty 5x5
frame for unfound (`???` follows). Name shifts from x=6/68 to x+9 so the
longest name (`BLOOD HOOK`, 39 px) still ends at x=116. Counters stay
`bit_count(mask, TrinketCount)` / `SnagCount`, so hauled snags (mask bits,
disappearing from the seabed) keep `SNAGS n/4` exact.

## Render / ink check (`tools/loot-ui-render.c`)

Run:

```sh
clang -std=c11 -O1 -g -Wall -Wextra -I src/game -I src/render \
  -I emu/include -I emu/shim -I emu/shim/u8g2 tools/loot-ui-render.c \
  src/game/*.c src/render/*.c emu/shim/canvas.c emu/shim/input.c \
  emu/build/libu8g2.a -o /tmp/loot-ui-render && /tmp/loot-ui-render /tmp/pa-loot2-pbms
```

Each line reports `ink=`, `clip127=` (non-structural ink at the right edge) and,
for card fixtures, `row57=` content ink inside the frames. All 22 frames have
`clip127=0`; all four trinket cards and the snag cards have `row57=0`.

| frame | ink | notes |
|---|---|---|
| `dock_gear` | 2404 | unchanged |
| `gear_trinkets` | 1807 | unchanged |
| `gear_lures` | 1713 | unchanged |
| `gear_baits` | 1828 | unchanged |
| `result_drop` | 2394 | catch card, `LootTrinket` drop, `FOUND:` suppressed |
| `result_bait` | 2514 | catch card, `FOUND: MAGGOT x2` |
| `result_trinket_rare` | 2485 | COMPASS, RARE frame, compass icon, `RARE ***` |
| `result_trinket_legendary` | 2967 | BLOOD HOOK, hatch frame + 4 stars, hook icon |
| `result_trinket_new` | 2391 | FEATHER, LEGENDARY + `NEW!` chip |
| `result_crate_trinket` | 2040 | TOOTH crate trinket, RARE + `NEW!` |
| `result_snag_bottle` | 2201 | unchanged |
| `result_snag_crate` | 2440 | unchanged (bait bonus) |
| `log_trinkets` | 993 | mask 0xC9: COMPASS/TOOTH R, FEATHER/BLOOD HOOK L + `???` |
| `log_snags` | 566 | unchanged |
| `log_trophies` | 632 | unchanged |
| `shop_jig` | 1554 | unchanged |
| `shop_spoon_owned` | 1806 | unchanged |
| `wait_snag_spot` | 1315 | present snag under bottomed lure, sparkle phase |
| `retrieve_snag_haul` | 1309 | present snag attached at lure |
| `wait_seabed_snags` | 1526 | home-water seabed with a present snag |
| `seabed_seed01` | 1469 | seed 0x0100, random placement |
| `seabed_seed02` | 1471 | seed 0x0200, different placement/objects |

PBMs converted to PNG at 4x and inspected: no overlap of the effect line with
the inner frame or legendary stars, NEW! chip contained in the band, icons
legible, R/L collection badges aligned, snags seated on the seabed row.

## Gates

- `make -s -C emu clean; make -s -C emu sim; make -s -C emu smoke`:
  `1525 ink pixels`, `smoke.pbm 1034 bytes`.
- `make -s -C emu barcheck`: `bar_check OK: 14 states, rows 7..63 clear, ...`.
- `/home/hermes/pocket-angler/.venv/bin/ufbt`: 18 `CC` entries == 18 `*.c`,
  `dist/pocket_angler.fap`, `APPCHK Target: 7, API: 88.2`.
- `sh tools/device-furi-sim.sh`: CAUGHT (current `--queue` dropped=0).
- `sh tools/device-furi-fw.sh`: CAUGHT, `vp_lockup_warnings=0`.
- Per-file `clang -std=c11 -Wall -Wextra -Werror -fsyntax-only` on every
  `src/render/*.c` and `tools/loot-ui-render.c`: clean.
- `node --check emu/dev.mjs`: OK.

## Risks / merge notes

- **Temporary shim in `src/game/**`**: `game.h` (`ResultTrinket` last enum value,
  `uint8_t result_trinket; bool result_trinket_new;` after `loot_anim_ms`),
  `loot.h` (`TrinketInfo.rarity`, `loot_snag_present` / `loot_snag_x` decls),
  `loot.c` (rarity initializers + a hash-based placement shim that also mixes
  `state->rng` so fixtures differ). The logic branch's real versions supersede
  these at merge; delete the blocks marked `LOOT2-UI TEMPORARY SHIM`. The shim
  is intentionally not stable over rng draws — do not ship it.
- **Logic branch also edits `tools/loot-ui-render.c`** (seen uncommitted in
  `pa-loot2-logic`): expect a merge conflict there; keep this branch's fixture
  list and guards, take logic's `loot_seed`-based seed setup if it differs.
- **Placement semantics**: logic's `loot_snag_present()` returns false once the
  `snags_mask` bit is set (hauled = gone forever), so an in-progress haul must
  keep `snag_hooked` set until resolve; the renderer skips the seabed id while
  `snag_hooked == id + 1` and draws it at the lure. Sparkle uses
  `loot_snag_present` / `loot_snag_x` directly, matching logic's `loot_snag_at`.
- **Effect line row**: moved from y=58 to y=52 because the double rarity frame
  has its inner bottom edge at row 61 and clipped the 3x5 glyphs at y=58..62.
  Row 57 is empty on the trinket card; the catch card's own `FOUND:` line stays
  at y=57 by design.
- **Legendary stars** use local positions (5/30 x 22/42) instead of
  `draw_catch_stars` (which sat at rows 20/49 and overlapped the effect line).
- **Fixtures are seed-dependent**: `seabed_seed01/02` call `game_init(0x0100)` /
  `game_init(0x0200)` (logic loot seed = `seed >> 8`) and also run
  `pick_home_snags()` for the shim; with logic merged the boot slot (56..120)
  always provides a home-water snag, so the fixtures remain valid.
- `src/game/**` edits in this branch are shim-only and must not be landed as-is.