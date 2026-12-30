# Loot UI (step 2-U): dock GEAR, gear screen, shop lures, drops, snag card, collection log, seabed snags

Branch `agent/loot-ui`, based on `dev` @ `d159f58`.

This is the **UI/input half** of the loot system. It follows the contract in
`prs/loot-foundation.md` and runs in parallel with the logic agent (2-L,
`src/game/**`). No `src/game/loot.*`, `save.c`, `fish.c`, `fight.c`, `cast.c`
or `bounty.c` files are touched.

## Files

| File | Change |
|---|---|
| `src/game/game.h` | `ScreenGear`, `DockActionGear` (4 dock actions), `ResultLoot` fallback, `ShopItemLureSpoon`/`ShopItemLureJig`, `LURE_COST_SPOON 180` / `LURE_COST_JIG 260`, gear/log shared constants, GameState LOOT-UI block right after `log_cursor` |
| `src/game/game.c` | shop lure price/buy, dock `GEAR` branch, `log_on_key` paging over 6 pages, `gear_on_key` + `gear_on_ok` (delimited block), gear denied countdown in `game_update`, `ScreenGear` input case |
| `src/render/menus.c` | 4-tile dock (29 px tiles, GEAR sprite/counter), GEAR screen, catch-card `FOUND:` line, `ResultLoot` snag card, fish-log collection pages, 6 page dots |
| `src/render/scene.c` | seabed snag sprites (`draw_snags`, `draw_snag_at`) at `SNAG_SPOTS` world x; `fx.h` include |
| `src/render/play.c` | `draw_snags` on cast/wait/retrieve; hauled snag attached to the lure in wait/retrieve; subtle bottom sparkle over a spot |
| `src/render/shop.c` | SPOON/JIG one-time rows: price, OWNED chip, held-drawn lure art, flash/negative, no tier track |
| `src/render/render.c`, `render.h` | `ScreenGear` dispatch, `draw_gear`, `draw_snags`, `draw_snag_at` declarations |
| `src/render/fx.c`, `fx.h` | `?` glyph added to the 3x5 font (collection `???`) |
| `README.md` | GEAR, lures/baits/trinkets, lure prices, drops, seafloor snags, collection pages, controls |
| `tools/loot-ui-render.c` | render harness: ink counts + PBM dumps for the new screens |

## Screens & controls

### Dock (4 tiles)
`CAST / GEAR / SHOP / LOG` in 29x42 tiles at x = 4, 35, 66, 97 (pitch 31, last
tile ends at 125). GEAR uses a round reel/gear sprite and a `n/8` trinket
counter. Labels use `FontSecondary` so the 4-letter labels fit the narrower
tile; selection highlight, halo, counters and the Bounty strip are unchanged.
`Left/Right` cycles all four; `OK` on GEAR sets `ScreenGear`; `Back` still goes
to mode select.

### GEAR screen (`ScreenGear`)
- Header: `GEAR` (FontPrimary) + coins top-right.
- Tabs at y=9..17: `TRINKETS / LURES / BAITS` in the 3x5 font, active tab
  white-on-black, plus a right-aligned section count (`3/8`, `2/3`, `2/4`).
- List: 5 visible rows at y=20..48 (pitch 6). The only section longer than 5
  rows is TRINKETS (NONE + 8); the window scrolls with the selection.
- Row: check icon at x=4 for the equipped / selected item, name at x=14,
  right-hand tag at x=122 (charges `n/5` for baits, `---` for locked).
- Bottom description line at y=53 in the 3x5 font (longest: `CURSED: FASTER,
  SNAP -60` / `LOCKED - BUY IN SHOP`), separator line at y=50.
- **TRINKETS**: row 0 `NONE`, rows 1..8 `TRINKETS[id]`. Owned shows the table
  name, unowned `???` + `---`. `OK` on `NONE` unequips; `OK` on the equipped
  trinket toggles it off; `OK` on a locked trinket denies (shake + Denied SFX).
- **LURES**: FLOAT / SPOON / JIG; owned shows the name, locked `---`; `OK` on
  an owned lure selects it, locked denies.
- **BAITS**: WORM / MAGGOT / MINNOW / CHEESE with `n/5` charges; `OK` on a
  0-charge bait denies; otherwise selects.
- Controls: `Left/Right` switch section (wrap), `Up/Down` move within the
  section (wrap), `OK` equip/select, `Back` returns to the dock with GEAR
  highlighted.
- Any accepted change sets `save_dirty`; denied feedback uses
  `gear_denied_ms = SHOP_DENIED_MS` (list shake, same timing as the shop) and
  `GameSfxDenied`.

### Shop lures
Rows after Rod / Line / Bait: **SPOON 180c** and **JIG 260c**, both one-time.
`game_shop_price` returns the constants, `shop_buy` checks
`lures_mask & bit`, subtracts coins, sets the bit and `lure_selected`, sets
`save_dirty` and returns `ShopFeedbackBought` (or `None` when already owned,
`Denied` when short on coins). The shop card draws a hand-coded 16x16 lure
at 2x in the hero box, shows an `OWNED` chip instead of the price and
`OWNED - PICK IN GEAR` as its description. The pager now has 5 dots.

### Result card drops
- Catch card: when `result_drop.kind != LootNone`, a centered 3x5 line at
  y=57 (below the size/coins row, frame row 63 clear):
  `FOUND: <TRINKET>`, `FOUND: <LURE> LURE`, `FOUND: <BAIT> xN`,
  `FOUND: <SNAG> +NC`. It is only drawn in catch-card mode, not on the log
  detail card.
- `ResultLoot`: calm full-frame snag card — `SNAGGED!` band (y=2..13), snag
  name (baseline 30), coin glyph + `+N` (FontBigNumbers, baseline 50), snag
  flavour line (y=52) and, for a sunken crate, the bonus item `FOUND:` line
  (y=58; row 57 stays clear). The snag id comes from `result_drop.id` when it
  is `LootSnag`, otherwise from `result_fish` (the crate-bonus case).

### Fish log collection pages
`LOG_PAGES_SPECIES = 3`, `LOG_PAGES_TOTAL = 6`.
`log_page` (0..5) is the visible page; `log_cursor` stays the species index so
the detail card is unchanged. `Left/Right` pages through all six (clamped at
both ends); `Up/Down` moves within the two species rows; `OK` opens the
detail card only on species pages. The header draws six pager dots starting
at x=90.
- Page 3 `TRINKETS n/8`: two columns x 4 rows, names or `???`.
- Page 4 `SNAGS n/4`: two columns x 2 rows.
- Page 5 `TROPHIES n/6`: two columns x 3 rows, species name when the
  `trophies_mask` bit is set, else `???`.
Heading + underline at y=12/y=18; items in the 3x5 font.

### Seabed snags
`draw_snags()` draws one small 1-bit object (boot / tin can / bottle / crate)
per `SNAG_SPOTS` entry at `(x0+x1)/2 - cam`, bottom row 57, using the same
`scene_cam_x` transform as landmarks/water and culling off-screen. The spot
being hauled (`snag_hooked == id + 1`) is skipped on the seabed; `play.c`
draws it attached below the lure in `draw_wait` / `draw_retrieve` instead.
When the lure is bottomed inside a spot (`loot_snag_at`), a two-dot sparkle
blinks next to the lure (~180 ms phase), and is hidden while biting or
hauling.

## Layout notes
- Menu screens stay inside 128x64; no bottom hint bar and no on-screen button
  instructions were added.
- Dock tiles are 29 px wide instead of 38 px (4 tiles x 31 pitch = 124 px).
- GEAR rows use the existing 3x5 pixel font (`pix_draw`) at 6 px pitch;
  labels/tabs are measured with `pix_width`.
- The `?` glyph was added to `pix_glyph` in `fx.c`; no existing string
  contained `?`, so old frames are unaffected.
- Catch-card `FOUND:` line sits at y=57..61, below the FontBigNumbers size
  row (baseline 55) and inside the card frame.
- Snag card: description y=52..56 and bonus y=58..62, row 57 clear.

## Render / ink check (`tools/loot-ui-render.c`)

`clang ... tools/loot-ui-render.c src/game/*.c src/render/*.c emu/shim/canvas.c
emu/shim/input.c emu/build/libu8g2.a -o /tmp/loot-ui-render && /tmp/loot-ui-render /tmp/pa-loot-ui`

| frame | ink | notes |
|---|---|---|
| `dock_gear` | 2404 | 4 tiles, GEAR selected |
| `gear_trinkets` | 1807 | NONE + COMPASS equipped |
| `gear_lures` | 1713 | FLOAT/SPOON owned, JIG locked |
| `gear_baits` | 1828 | WORM/MAGGOT counted, MINNOW/CHEESE at 0/5 |
| `result_drop` | 2501 | PERCH + `FOUND: COMPASS` |
| `result_bait` | 2514 | PERCH + `FOUND: MAGGOT x2` |
| `result_snag_bottle` | 2201 | SNAGGED! + RIVER BOTTLE +11 |
| `result_snag_crate` | 2440 | SUNKEN CRATE +27 + `FOUND: CHEESE x2` |
| `log_trinkets` | 693 | 3/8, COMPASS/ANCHOR/FLOAT |
| `log_snags` | 566 | 2/4 |
| `log_trophies` | 632 | 2/6 |
| `shop_jig` | 1554 | 260c, 5 dots |
| `shop_spoon_owned` | 1806 | OWNED chip |
| `wait_snag_spot` | 1289 | boot on seabed, lure bottomed, sparkle |
| `retrieve_snag_haul` | 1326 | crate attached at lure |
| `wait_seabed_snags` | 1312 | boot visible at world 83 |

PBMs were converted to PNG and inspected for overlap/clipping; the dock,
GEAR tabs, drop line, snag card and collection pages are clear at 128x64.

## Gates
- `make -s -C emu clean; make -s -C emu sim; make -s -C emu smoke`:
  **1525 ink pixels**, `smoke.pbm 1034 bytes` (title unchanged).
- `make -s -C emu barcheck`: `bar_check OK: 14 states, rows 7..63 clear, ...`.
- `/home/hermes/pocket-angler/.venv/bin/ufbt -c` then `ufbt`: **18 CC / 18
  `.c`**, `dist/pocket_angler.fap`, `APPCHK Target: 7, API: 88.2`.
- `tools/loot-check`, `fight-feel-check`, `bounty-check`, `bigfish-check`,
  `jig-check`, `map-boat-check`, `verify-autoplay`, `hunt-core-checks`: pass.
- Per-file `clang -std=c11 -Wall -Wextra -Werror -fsyntax-only` on every
  `src/game/*.c` and `src/render/*.c`: pass (also on `tools/loot-ui-render.c`).
- `sh tools/device-furi-sim.sh`: CAUGHT, queue dropped=0.
- `sh tools/device-furi-fw.sh`: CAUGHT, `vp_lockup_warnings=0`.
- `node --check emu/dev.mjs`: OK.
- A throwaway input harness (outside the repo) verified dock -> GEAR,
  trinket equip/toggle/unequip, locked trinket/lure denial, 0-charge bait
  denial, lure shop prices + one-time buy, and 6-page log paging.

## Risks / merge notes
- **Logic merge (2-L):** `ResultLoot` is added as the last `ResultKind` value
  with `// loot-ui: dedupe with logic merge`; `game.h` already has
  `result_drop`, `snag_hooked`, `loot_anim_ms`. The snag card reads snag id
  from `result_drop.id` when `result_drop.kind == LootSnag`, else from
  `result_fish`; if L stores the crate bonus in `result_drop` and the snag id
  somewhere else, this fallback may show the wrong snag name for crate
  bonuses (coins still come from `result_coins`).
- `log_on_key`, `dock_on_key` and `game_update` have small loot-ui additions
  outside the strict `ScreenGear` block because paging/dock entry/denied
  countdown require them; they are delimited with `loot-ui` comments where
  useful. The GameState UI block is the only struct change after
  `log_cursor`.
- `ShopItem` gained two enum values after the existing ones (`Count` moved
  from 3 to 5); the shop pager and dots use `ShopItemCount`.
- `fx.c` gained a `?` glyph (3x5 font); old frames are unchanged (no prior
  string used `?`).
- `tools/loot-ui-render.c` is a dev harness only and is not listed in
  `application.fam`.
