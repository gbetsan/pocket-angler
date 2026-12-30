# Gear UI: shop-style focus card for the GEAR screen

Branch `agent/gear-ui`, base `dev` @ `dacb871`, worktree
`/home/hermes/worktrees/pa-gear-ui`.

The owner asked for the gear selector to feel like the full-screen shop card
("bigger wow effect than a single line"). This branch replaces the 5-row list
+ one-line description in `draw_gear` with a framed focus card: preview tray
with 2x item art, rarity frame, state chip, tier pips, effect/status lines
and a pager strip with chevrons. Everything else is unchanged: the GEAR top
bar, the TRINKETS / LURES / BAITS tabs on Left/Right, the collection count,
the row/cursor model (`gear_section`, `gear_cursor[section]`: trinkets row 0
= NONE, rows 1..8 = ids 0..7; lures 0..2; baits 0..3), `gear_on_key` and the
save fields are untouched. No `src/game/**`, `src/main.c` or `emu/**` edit.

## Files

| File | Change |
|---|---|
| `src/render/menus.c` | `draw_gear` rewritten: focus card (tray, rarity frame, halo/hatch, chip, R/L badge, name, effect + tier/charge lines, pips, pager strip); small local 3x5 glyph helper for `% & : ,`; `gear_art.h` include |
| `src/render/gear_art.h` | new: 8 hand-coded 14x14 3-level ASCII icons — empty hook (NONE), FLOAT / SPOON / JIG lures, WORM / MAGGOT / MINNOW / CHEESE baits |
| `tools/loot-ui-render.c` | gear fixtures expanded to 11 frames (NONE, RARE equipped, LEGENDARY owned / equipped, locked + denied, lures selected / owned / locked, baits owned / equipped / empty), each with the row-57 guard |
| `README.md` | GEAR screen description + `loot-ui-render` row |
| `prs/gear-ui.md` | this note |

## Layout (128x64, 1-bit)

```
cols 0                                                          127
row  0.. 8  GEAR                                       (o) 1234
row  9..16  [TRINKETS]   LURES    BAITS                    4/8
row 18      ─────────────────────────────────────────────────── (hairline x2..125)
row 19..56  ┌ outer frame x2..125 ──────────────────────────────┐
            │ (rich: inner frame x4..123 rows 21..54, gutter     │
            │  corners/legendary creeping hatch rows 20/55, x3)  │
            │ ┌ tray 36x32 ┐  [R]   ┌─ ✓ EQUIPPED ─┐  rows 22..32│
            │ │ x5..40     │        │  (chip 11 high)  │         │
            │ │ 30x30 art  │  NAME in FontPrimary       rows 33..40│
            │ │ halo/hatch │  EFFECT / STATUS line       rows 42..46│
            │ └────────────┘  TIER or CHARGES line + pips rows 48..52│
            └────────────────────────────────────────────────────┘
row 57      (clear inside the card)
row 58..62     <   ■ □ □ □ □ □ □ □ □   2/9   >   (5x5 dots, n/N, chevrons)
```

- **Header** unchanged: `GEAR` FontPrimary baseline 9, `draw_coin_top_right`
  at 124/9, tabs at x 4/44/74 (pix 3x5 y=11, active inverted box x-2,y=9,w+5,
  h=8), collection count right-aligned at 124/11, hairline `x 2..125` row 18.
- **Card frame**: outer `(2,19,124,38)` → rows 19..56, x 2..125. Rich states
  add inner `(4,21,120,34)` (rows 21..54) with the trinket card's gutter
  language: RARE / owned lure / charged bait = 1 px corner dots at
  (8,20),(119,20),(8,55),(119,55); LEGENDARY = creeping diagonal hatch in the
  2 px gutter (phase `now_ms/100 & 3`, same as `draw_catch_frame`). Dormant
  states (NONE, locked trinket, locked lure, 0-charge bait) keep the single
  outer frame.
- **Preview tray** `(5,22,36,32)` → rows 22..53, x 5..40. Owned: radial Bayer
  halo centred (23,38), clipped to the tray interior, then 14x14 art at 2x
  (`draw_spr3`, generated 1 px white outline, 30x30 at x 8..37, rows 23..52).
  Dormant: animated 1/4 hatch in the tray interior (phase `now_ms/100 & 3`),
  then either the art (empty hook / dim empty bait) or a white-cleared
  `ICON_LOCK` at 2x for locked rows. Equipped items add 4 corner brackets
  inside the tray (`draw_brackets(7,24,32,28,4)`).
- **Right column** x=46..122:
  - chip at rows 22..32 right-aligned to x=121 (11 px high, shop chip family:
    1 px frame + 5x5 badge + FontPrimary label, `w = text + 16` with badge,
    badge box x0+1..x0+9, text x0+12); equipped chips pulse the badge to a
    black box with white icon at `now_ms/400` even; denied flashes the whole
    chip inverted (and shakes everything ±1 px, `gear_denied_ms < 250`).
  - boxed R/L tier badge 7x7 at (46,24) for owned trinkets.
  - name FontPrimary baseline 41 (x 46, rows 33..40).
  - effect / status line pix 3x5 at x 46, y 42 (rows 42..46), max 19 chars
    (77 px); the long BLOOD HOOK line wraps at the last space
    (`CURSED: FASTER,` / `SNAP -60`).
  - tier / charge line pix 3x5 at x 46, y 48 (rows 48..52): rarity word
    (`RARE` / `LEGENDARY`) for owned trinkets, `LURE n/3` for owned lures,
    `CHARGES n/5` for baits, `NOT FOUND YET` / `DROPS FROM FISH` for locked
    trinkets, coin glyph + price for locked lures, `NO BONUS` /
    `NO TRINKET WORN` for NONE.
  - star pips: `rarity + 1` capped 4, 5x5 `SPR_STAR` right-aligned to x=121 at
    y 48; RARE 3 stars, LEGENDARY 4 stars that twinkle (alternate 3x3 plus
    spark at `now_ms/400` odd, like the card sparks).
  - charge pips: 5 boxes 5x5 at pitch 6 from x=93..121, filled up to
    `bait_count`, empty framed.
- **Strip** (outside the card, rows 58..62): one 5x5 dot per row (selected
  filled, others framed — same language as `shop_status`), pitch 9, centred
  (`n=9`: x 26..102; `n=3`: x 53..75; `n=4`: x 48..79); `n/N` in pix 3x5 at
  y 58 right-aligned to x 118; `ICON_CHEV_L` at (3,59) and `ICON_CHEV_R` at
  (122,59) blinking at the shop's 400 ms cadence.
- No bottom hint bar; no on-screen button instructions; row 57 is empty and
  rows 57..60 inside the card carry no content ink (inner frame bottom row
  54, outer bottom row 56).

## State matrix

| section | row | state | chip | name | line 1 | line 2 / right | tray | frame |
|---|---|---|---|---|---|---|---|---|
| TRINKETS | 0 | NONE active | `✓ EQUIPPED` | NO TRINKET | EMPTY HOOK | NO BONUS | hatch + empty hook | single |
| TRINKETS | 0 | NONE idle | `NONE` | NO TRINKET | EMPTY HOOK | NO TRINKET WORN | hatch + empty hook | single |
| TRINKETS | 1..8 | owned + equipped | `✓ EQUIPPED` (pulse) | name | desc (wraps) | rarity / wrapped part + pips | halo + art + brackets | double + dots/hatch |
| TRINKETS | 1..8 | owned, not equipped | `★ OWNED` | name | desc (wraps) | rarity / wrapped part + pips | halo + art | double + dots/hatch |
| TRINKETS | 1..8 | not found | `🔒 LOCKED` | `???` | NOT FOUND YET | DROPS FROM FISH | hatch + lock | single |
| LURES | 0..2 | owned + selected | `✓ EQUIPPED` (pulse) | name | desc | LURE n/3 | halo + art + brackets | double + dots |
| LURES | 0..2 | owned, not selected | `★ OWNED` | name | desc | LURE n/3 | halo + art | double + dots |
| LURES | 1..2 | locked | `🔒 LOCKED` | name | LOCKED - SHOP ONLY | coin + 180 / 260 | hatch + lock | single |
| BAITS | 0..3 | selected, charges > 0 | `✓ EQUIPPED` (pulse) | name | desc | CHARGES n/5 + pips | halo + art + brackets | double + dots |
| BAITS | 0..3 | not selected, charges > 0 | `★ OWNED` | name | desc | CHARGES n/5 + pips | halo + art | double + dots |
| BAITS | 0..3 | selected, 0 charges | `✓ EQUIPPED` (pulse) | name | NO CHARGES LEFT | CHARGES 0/5 + empty pips | hatch + art + brackets | single |
| BAITS | 0..3 | not selected, 0 charges | `▤ EMPTY` | name | NO CHARGES LEFT | CHARGES 0/5 + empty pips | hatch + art | single |

Denied `OK` (locked trinket / locked lure / 0-charge bait): `gear_denied_ms`
< 250 → content dx = `(ms/50)&1 ? +1 : -1`, chip inverted when odd; sound and
state changes stay in `gear_on_key` (unchanged).

## Feedback / animation (no rng, no new GameState fields)

Everything is derived from `state->now_ms` and the existing `gear_denied_ms`:
legendary halo breathe 150 ms, equipped halo +1 radius/+2 strength at 400 ms,
legendary star twinkle at 400 ms, equipped chip badge pulse at 400 ms,
frame hatch phase 100 ms, tray hatch phase 100 ms, strip chevrons 400 ms
(same as shop). No equipment-change edge is detectable in a `const` render,
so the equipped accent is a continuous subtle pulse instead of a one-shot
flash; the denied cue reuses the existing shake timer.

## Render / ink check (`tools/loot-ui-render.c`)

Run:

```sh
clang -std=c11 -O1 -g -Wall -Wextra -I src/game -I src/render \
  -I emu/include -I emu/shim -I emu/shim/u8g2 tools/loot-ui-render.c \
  src/game/*.c src/render/*.c emu/shim/canvas.c emu/shim/input.c \
  emu/build/libu8g2.a -o /tmp/loot-ui-render && /tmp/loot-ui-render /tmp/pa-gear-pbms
```

All 30 frames report `clip127=0`; all 11 gear frames report `row57=0`.

| frame | ink | guard | notes |
|---|---|---|---|
| `dock_gear` | 2404 | — | unchanged (pixel-identical to base) |
| `gear_trinkets` | 2758 | clip127=0 row57=0 | COMPASS equipped RARE, halo, chip pulse |
| `gear_trinkets_none` | 2438 | clip127=0 row57=0 | NONE active, empty-hook hatch tray |
| `gear_trinkets_legendary` | 2681 | clip127=0 row57=0 | FEATHER, OWNED, legendary hatch + stars |
| `gear_trinkets_legendary_eq` | 2979 | clip127=0 row57=0 | BLOOD HOOK equipped, wrapped desc, pips |
| `gear_trinkets_locked` | 2277 | clip127=0 row57=0 | PENNY locked + denied dx=+1 / chip flash |
| `gear_lures` | 2409 | clip127=0 row57=0 | SPOON selected, bobber/spoon/jig strip |
| `gear_lures_owned` | 2235 | clip127=0 row57=0 | SPOON owned, FLOAT selected |
| `gear_lures_locked` | 1975 | clip127=0 row57=0 | JIG locked, coin + 260 |
| `gear_baits` | 2368 | clip127=0 row57=0 | MAGGOT owned 2/5, WORM selected |
| `gear_baits_equipped` | 2523 | clip127=0 row57=0 | WORM selected 3/5, brackets + halo pulse |
| `gear_baits_empty` | 2195 | clip127=0 row57=0 | MINNOW 0/5, EMPTY chip, empty pips |

PBMs converted to PNG at 4x and inspected: art legible at 2x, chip badge and
text separated, locked text fits inside the inner frame (x 46..116), pips
align with `CHARGES n/5`, strip dots/n/N/chevrons clear of the card and of
each other. All non-gear fixtures are pixel-identical to the base
(`git archive dacb871 src` build compared byte-for-byte).

## Gates

- `make -s -C emu clean && make -s -C emu sim && make -s -C emu smoke`:
  `1525 ink pixels`, `build/smoke.pbm 1034 bytes` (title unchanged).
- `make -s -C emu barcheck`: `bar_check OK: 14 states, rows 7..63 clear`.
- `/home/hermes/pocket-angler/.venv/bin/ufbt`: 18 `CC` entries / 18 `src/**/*.c`
  in `compile_commands.json`, `dist/pocket_angler.fap` built, `APPCHK Target:
  7, API: 88.2`.
- `sh tools/device-furi-sim.sh`: current CAUGHT, `--queue dropped=0`
  (prefix --queue dropped=13 as expected); `sh tools/device-furi-fw.sh`:
  CAUGHT, `vp_lockup_warnings=0`, `gui_q_overflows=0`.
- `tools/loot-ui-render.c`: 30 frames, every `clip127=0`, every gear
  `row57=0`; `tools/loot-e2e-check.c` unchanged and passing (`loot_e2e_check
  OK`, `e2e_gear` x=[2..125], max x < 127).
- `loot-check`, `loot-logic-check`, `fight-feel-check`, `bounty-check`,
  `bigfish-check`, `jig-check -DJIG_WRAP`, `map-boat-check`,
  `boat-turn-check`, `verify-autoplay`, `hunt-core-checks`,
  `bounty-rng-check.sh` all OK.
- Per-file `clang -std=c11 -Wall -Wextra -Werror -fsyntax-only` on every
  `src/render/*.c` and `tools/loot-ui-render.c`: clean.
- ASan+UBSan render fuzz: 4000 randomized gear states (out-of-range
  section/cursor/masks/ids/timers) + exhaustive section × row × phase sweep
  through `game_draw`: clean.
- `node --check emu/dev.mjs`: OK.

## Risks / notes

- **No new GameState fields**: animation uses `now_ms` and `gear_denied_ms`
  only. The equipped accent is continuous, not an equip-edge flash.
- **Local glyphs**: `fx.c`'s 3x5 font lacks `% & : ,`; the old gear line
  silently dropped them. The gear card draws those four locally in
  `menus.c` so `fx.c` and every other screen stay pixel-identical (verified
  byte-for-byte against the base).
- **Locked lure text**: the old `LOCKED - BUY IN SHOP` is 20 chars (79 px)
  and overlapped the inner frame in the 77 px column; the card shows
  `LOCKED - SHOP ONLY` (71 px) plus the shop price with a coin glyph on line
  2 instead.
- **Chevrons**: FontPrimary `<` / `>` at baseline 63 ink row 57 at x=6 and
  x≥120, which would trip the row-57 keep-clear guard; the strip uses the
  3x5 `ICON_CHEV_L/R` at y=59 with the same 400 ms blink as the shop.
- **Card top edge**: the outer frame row 19 sits directly under the row-18
  hairline, reading as a heavy 2 px header divider; intentional.
- **Locked trinkets** hide name, art and rarity (`???`, single frame, lock
  tray) like the log collection; locked lures keep the shop name but hide
  the art until bought.
- `gear_on_key`, the E2E row model and all `src/game/**` files are untouched,
  so no merge risk with the parallel haptics branch outside `menus.c` /
  `README.md` / `tools/loot-ui-render.c`.