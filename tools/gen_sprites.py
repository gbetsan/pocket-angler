#!/usr/bin/env python3
"""Generate src/sprites.h and src/sprites.c from the 3-level sprite art.

Run from the repo root:  python3 tools/gen_sprites.py

Sprite grammar (UI research 01, docs/ui-research/01-sprites-icons.html):
    '#' ink, '-' opaque white, '.' clear

Fish frames live in per-species/size directories under
docs/ui-research/01-sprites/fish/<species>/<normal|large>/ as
frame_a.txt, frame_b.txt and meta.json; manifest.json indexes all twelve
classes. World props and icons are the ASCII art below (from the same
research sheet). Outlined variants are generated here: +2 px on both axes
with every 8-neighbour of an opaque pixel filled with opaque white.

Each sprite packs rows LSB-first into rb = ceil(w / 8) bytes per row and is
emitted as two arrays, ink[] and mask[], for 2 * h * rb bytes per sprite.
"""

import json
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
FISH_DIR = ROOT / "docs" / "ui-research" / "01-sprites"

# Species order matches the SPECIES table in src/game_data.c.
SPECIES = [
    ("minnow", "MINNOW"),
    ("perch", "PERCH"),
    ("bream", "BREAM"),
    ("pike", "PIKE"),
    ("catfish", "CATFISH"),
    ("golden_carp", "CARP"),
]

# (directory under fish/<species>/, C name suffix)
SIZES = [("normal", ""), ("large", "_L")]
FRAMES = [("frame_a", ""), ("frame_b", "_F2")]

WORLD = {
    "BOAT": [
        "...............###......",
        "...#################....",
        "..#################-#...",
        ".#####################..",
        ".###------##------####..",
        "..###################...",
        "....###############.....",
        "......##########........",
    ],
    "ANGLER_REST": [
        "..####..",
        ".######.",
        "..##-#..",
        "..####..",
        ".##-###.",
        ".######.",
        ".######.",
        "..####..",
    ],
    "ANGLER_PULL": [
        ".####...",
        "######..",
        ".##-#...",
        ".####...",
        "##-#####",
        "######..",
        "######..",
        ".####...",
    ],
    "ANGLER_REEL": [
        "...####.",
        "..######",
        "...##-#.",
        "...####.",
        "..##-###",
        "..####-#",
        "..######",
        "...####.",
    ],
    "LURE": [
        "..##.",
        ".##-#",
        ".#-##",
        "..##.",
        "..#..",
    ],
    "KELP_A": [
        "...##.",
        "..##.#",
        "...-#.",
        "..###.",
        ".##.#.",
        "..##..",
        "..#-#.",
        ".##.##",
        "..##..",
        "..##.#",
    ],
    "KELP_B": [
        "..##..",
        ".##.#.",
        "..-#..",
        ".###..",
        "##.#..",
        ".##...",
        ".#-#..",
        "##.##.",
        ".##...",
        ".##.#.",
    ],
    "WEED": [
        ".##.",
        "#-.#",
        ".##.",
        "###.",
        ".###",
    ],
    "ROCK_A": [
        "...###..",
        ".#--###.",
        "#-######",
        "########",
    ],
    "ROCK_B": [
        "..###.",
        "#--###",
        "######",
    ],
    "GRASS": [
        ".#.#.",
        "#.#.#",
        "#####",
    ],
    "SHELL": [
        "..#..",
        ".#-#.",
        "#####",
    ],
    "STARFISH": [
        "..#..",
        ".###.",
        "##-##",
        ".###.",
        ".#.#.",
    ],
    "CREST_A": [
        ".###..",
        "#...##",
    ],
    "CREST_B": [
        "..###.",
        ".#...#",
    ],
    "GLINT": [
        "##..##.",
        "..##..#",
    ],
    "SPLASH": [
        "..#..#..#..",
        ".###.#.###.",
        "###.#-#..##",
        "####-#-####",
        "...#####...",
    ],
    "BUBBLE": [
        ".#.",
        "#.#",
        ".#.",
    ],
    "CLOUD": [
        "........####------------",
        "......##----##--####----",
        "....##--------##----##--",
        "...#------------------#-",
        "..#--------------------#",
        ".######################-",
    ],
}

ICONS = {
    "COIN": [
        ".###.",
        "#--##",
        "#-###",
        "##-##",
        ".###.",
    ],
    "STAR": [
        "..#..",
        ".###.",
        "#####",
        ".###.",
        ".#.#.",
    ],
    "BADGE_NEW": [
        "..#..",
        "..#..",
        "##-##",
        "..#..",
        "..#..",
    ],
    "BADGE_BEST": [
        "#.#.#",
        "#.#.#",
        "#####",
        ".###.",
        ".###.",
    ],
    "PAGER_ON": [
        "###",
        "###",
        "###",
    ],
    "PAGER_OFF": [
        "###",
        "#.#",
        "###",
    ],
    "CHEV_L": [
        "...#",
        "..##",
        ".##.",
        "##..",
        ".##.",
        "..##",
        "...#",
    ],
    "CHEV_R": [
        "#...",
        "##..",
        ".##.",
        "..##",
        ".##.",
        "##..",
        "#...",
    ],
    "ARROW_DOWN": [
        "#####",
        ".###.",
        "..#..",
    ],
    "ARROW_UP": [
        "..#..",
        ".###.",
        "#####",
    ],
    "TAB_CAST": [
        "......##",
        ".....#.#",
        "....#..#",
        "...#...#",
        "..#..#.#",
        ".#..#..#",
        "#....###",
        ".......#",
    ],
    "TAB_SHOP": [
        "..####..",
        ".#....#.",
        ".#....#.",
        "########",
        "#--##--#",
        "#--##--#",
        "#--##--#",
        "########",
    ],
    "TAB_LOG": [
        "..###...",
        ".#-##.#.",
        "#####.#.",
        ".#-##.#.",
        "..###...",
        "........",
        "........",
        "........",
    ],
    "PAUSE": [
        "........",
        ".##..##.",
        ".##..##.",
        ".##..##.",
        ".##..##.",
        ".##..##.",
        ".##..##.",
        "........",
    ],
    "SOUND_ON": [
        "...#....",
        "..##....",
        ".###.#..",
        "####..#.",
        "####...#",
        "####..#.",
        ".###.#..",
        "..##....",
    ],
    "SOUND_OFF": [
        "...#....",
        "..##....",
        ".###....",
        "####.#.#",
        "####..#.",
        "####.#.#",
        ".###....",
        "..##....",
    ],
    "ITEM_ROD": [
        "......##",
        ".....##.",
        "....#...",
        "...#....",
        "..#.#...",
        ".#..#...",
        "#.......",
        "........",
    ],
    "ITEM_LINE": [
        ".######.",
        "#-#--#-#",
        "#-#--#-#",
        "#------#",
        "#-#--#-#",
        "#-#--#-#",
        ".######.",
        "........",
    ],
    "ITEM_BAIT": [
        "...##...",
        "..#--#..",
        "..#--#..",
        "...##...",
        "...#....",
        "..###...",
        "...#....",
        "...#....",
    ],
    "DEPTH_NEAR": [
        ".##..##..###",
        ".........###",
        "..####...###",
        ".#-####.....",
        ".######..###",
        "..###.#..#.#",
        ".........###",
        "............",
        ".........###",
        ".........#.#",
        ".........###",
        "............",
    ],
    "DEPTH_MID": [
        ".##..##..###",
        ".........#.#",
        ".........###",
        "............",
        ".........###",
        "..####...###",
        ".#-####..###",
        ".######.....",
        "..###.#..###",
        ".........#.#",
        ".........###",
        "............",
    ],
    "DEPTH_FAR": [
        ".##..##..###",
        ".........#.#",
        ".........###",
        "............",
        ".........###",
        ".........#.#",
        ".........###",
        "............",
        "..####...###",
        ".#-####..###",
        ".######..###",
        "..###.#.....",
    ],
}

# Icons that also get a generated 7x7 outlined twin for busy backgrounds.
OUTLINED_ICONS = ["COIN", "STAR", "BADGE_NEW", "BADGE_BEST"]

# Sheet byte budget: 53 base sprites (974 B) + 10 outlined (322 B) +
# 12 hand-drawn large fish frames (608 B) = 75 sprites, 1904 B.
EXPECTED_COUNT = 75
EXPECTED_BYTES = 1904


def check_rows(name: str, rows: list[str]) -> None:
    if not rows:
        raise ValueError(f"{name}: empty sprite")
    w = len(rows[0])
    if w == 0:
        raise ValueError(f"{name}: empty row")
    for row in rows:
        if len(row) != w:
            raise ValueError(f"{name}: ragged row {row!r} (expected {w} columns)")
        for ch in row:
            if ch not in "#-.":
                raise ValueError(f"{name}: bad pixel {ch!r} in {row!r}")


def outline(rows: list[str]) -> list[str]:
    """Grow by 2 px on both axes and fill the 1-px 8-neighbour halo white."""
    h = len(rows)
    w = len(rows[0])
    out = [["."] * (w + 2) for _ in range(h + 2)]
    for r, row in enumerate(rows):
        for c, ch in enumerate(row):
            out[r + 1][c + 1] = ch
    for r, row in enumerate(rows):
        for c, ch in enumerate(row):
            if ch not in "#-":
                continue
            for dr in (-1, 0, 1):
                for dc in (-1, 0, 1):
                    rr, cc = r + 1 + dr, c + 1 + dc
                    if out[rr][cc] == ".":
                        out[rr][cc] = "-"
    return ["".join(row) for row in out]


def pack(rows: list[str]) -> tuple[list[int], list[int]]:
    check_rows("?", rows)
    h = len(rows)
    w = len(rows[0])
    rb = (w + 7) // 8
    ink = [0] * (h * rb)
    mask = [0] * (h * rb)
    for r, row in enumerate(rows):
        for c, ch in enumerate(row):
            idx = r * rb + (c >> 3)
            bit = 1 << (c & 7)
            if ch == "#":
                ink[idx] |= bit
            elif ch == "-":
                mask[idx] |= bit
    return ink, mask


def load_fish() -> tuple[list[tuple[str, list[str]]], list[tuple[str, list[str]]]]:
    """Walk the per-species/size source directories, validated by manifest.json."""
    manifest = json.loads((FISH_DIR / "manifest.json").read_text())
    by_species = {}
    for entry in manifest["species"]:
        by_species[entry["species"]] = entry

    sprites: list[tuple[str, list[str]]] = []
    outlined: list[tuple[str, list[str]]] = []
    normal_frames = 0
    large_frames = 0
    class_bytes = {"normal": 0, "large": 0}
    total_frames = 0
    total_bytes = 0

    for dir_name, cname in SPECIES:
        entry = by_species.get(dir_name)
        if entry is None:
            raise ValueError(f"manifest.json is missing species {dir_name!r}")
        for size, size_suffix in SIZES:
            info = entry["sizes"].get(size)
            if info is None:
                raise ValueError(f"manifest.json is missing {dir_name}/{size}")
            cls_dir = FISH_DIR / info["dir"]
            meta = json.loads((cls_dir / "meta.json").read_text())
            w, h, rb = meta["w"], meta["h"], meta["rb"]
            frame_cost = meta["bytes_per_frame"]
            if rb != (w + 7) // 8:
                raise ValueError(f"{cls_dir}: rb={rb} does not match ceil({w}/8)")
            if frame_cost != 2 * h * rb:
                raise ValueError(f"{cls_dir}: bytes_per_frame={frame_cost}, expected {2 * h * rb}")
            if (w, h, rb, frame_cost) != (info["w"], info["h"], info["rb"], info["bytes_per_frame"]):
                raise ValueError(f"{cls_dir}: meta.json disagrees with manifest.json")
            if meta["frames"] != len(FRAMES):
                raise ValueError(f"{cls_dir}: expected {len(FRAMES)} frames")
            frames = []
            for fname, _ in FRAMES:
                rows = (cls_dir / f"{fname}.txt").read_text().strip().split("\n")
                check_rows(f"{dir_name}/{size}/{fname}", rows)
                if len(rows) != h or any(len(row) != w for row in rows):
                    raise ValueError(f"{cls_dir}/{fname}.txt: expected {w}x{h}")
                frames.append(rows)
            sprites.append((cname + size_suffix, frames[0]))
            sprites.append((cname + size_suffix + "_F2", frames[1]))
            class_bytes[size] += frame_cost * len(FRAMES)
            total_frames += len(FRAMES)
            total_bytes += frame_cost * len(FRAMES)
            if size == "large":
                large_frames += len(FRAMES)
            else:
                normal_frames += len(FRAMES)
                outlined.append((cname + "_O", outline(frames[0])))

    # Image-level manifest totals.
    totals = manifest["totals"]
    if totals["frames"] != total_frames or totals["size_classes"] != len(SPECIES) * len(SIZES):
        raise ValueError("manifest.json totals do not match the source directories")
    if totals["normal_frames_2x_bytes"] != class_bytes["normal"]:
        raise ValueError("manifest.json normal byte total does not match the frames")
    if totals["large_frames_2x_bytes"] != class_bytes["large"]:
        raise ValueError("manifest.json large byte total does not match the frames")
    if totals["normal_frames_2x_bytes"] + totals["large_frames_2x_bytes"] != total_bytes:
        raise ValueError("manifest.json total byte count does not match the frames")
    if total_frames != 24 or large_frames != 12 or normal_frames != 12:
        raise ValueError(f"unexpected frame counts: {normal_frames} normal, {large_frames} large")

    # Every fish directory on disk must be indexed by the manifest.
    listed = {info["dir"] for entry in manifest["species"] for info in entry["sizes"].values()}
    on_disk = {
        str(p.relative_to(FISH_DIR))
        for p in (FISH_DIR / "fish").glob("*/*")
        if p.is_dir()
    }
    if listed != on_disk:
        raise ValueError(f"manifest.json does not cover fish dirs: {sorted(on_disk - listed)}")

    return sprites, outlined


def c_name(name: str) -> str:
    return f"SPR_{name}"


def emit_bytes(lines: list[str], arr: str, data: list[int]) -> None:
    lines.append(f"static const uint8_t {arr}[{len(data)}] = {{")
    for i in range(0, len(data), 12):
        chunk = ", ".join(f"0x{b:02X}" for b in data[i : i + 12])
        lines.append(f"    {chunk},")
    lines.append("};")


def main() -> None:
    fish, fish_outlined = load_fish()

    sprites: list[tuple[str, list[str]]] = []
    # normal/large frames grouped per species so the table mirrors the art.
    fish_map = dict(fish)
    for _, cname in SPECIES:
        for _, suffix in SIZES:
            for _, fsuffix in FRAMES:
                sprites.append((cname + suffix + fsuffix, fish_map[cname + suffix + fsuffix]))
    for name, rows in fish_outlined:
        sprites.append((name, rows))
    for name, rows in WORLD.items():
        sprites.append((name, rows))
    for name, rows in ICONS.items():
        sprites.append((name, rows))
    for name in OUTLINED_ICONS:
        sprites.append((name + "_O", outline(ICONS[name])))

    seen = set()
    report = []
    total_bytes = 0
    for name, rows in sprites:
        if name in seen:
            raise ValueError(f"duplicate sprite name {name}")
        seen.add(name)
        check_rows(name, rows)
        w, h = len(rows[0]), len(rows)
        rb = (w + 7) // 8
        cost = 2 * h * rb
        total_bytes += cost
        report.append((name, w, h, rb, cost))
    if len(sprites) != EXPECTED_COUNT or total_bytes != EXPECTED_BYTES:
        raise ValueError(
            f"sprite set is {len(sprites)} sprites / {total_bytes} B; "
            f"expected {EXPECTED_COUNT} / {EXPECTED_BYTES}"
        )

    # src/render/sprites.h - declarations, tables and self-check entry point.
    hdr = [
        "// Generated by tools/gen_sprites.py - do not edit by hand.",
        "//",
        "// 3-level 1-bit sprites: ink[] paints black, mask[] paints opaque white",
        "// (it clears whatever sits behind it); clear pixels leave the canvas as",
        "// is. Rows are packed LSB-first, rb = ceil(w / 8) bytes per row, and a",
        "// sprite costs 2 * h * rb bytes.",
        "#pragma once",
        "",
        "#include <stdbool.h>",
        "#include <stdint.h>",
        "",
        "typedef struct {",
        "    uint8_t w;",
        "    uint8_t h;",
        "    uint8_t rb;",
        "    const uint8_t* ink;",
        "    const uint8_t* mask;",
        "} Spr;",
        "",
        "// Fish species order matches SPECIES in src/game_data.c.",
        "#define FISH_SPECIES_COUNT 6u",
        "#define FISH_SIZE_NORMAL 0u",
        "#define FISH_SIZE_LARGE 1u",
        "#define FISH_FRAME_A 0u",
        "#define FISH_FRAME_B 1u",
        "",
    ]
    for name, w, h, rb, cost in report:
        hdr.append(f"// {name}: {w}x{h}, {cost} B")
        hdr.append(f"extern const Spr {c_name(name)};")
    hdr.extend(
        [
            "",
            "// [species][size][frame]: normal/large, frame A/B (art faces left; the",
            "// blitter mirrors it).",
            "extern const Spr* const SPR_FISH[FISH_SPECIES_COUNT][2][2];",
            "// Outlined normal frame A per species (catch card / log detail).",
            "extern const Spr* const SPR_FISH_O[FISH_SPECIES_COUNT];",
            "",
            "extern const Spr* const SPR_ALL[];",
            "extern const uint16_t SPR_ALL_COUNT;",
            f"#define SPR_ALL_BYTES {EXPECTED_BYTES}u",
            "",
            "// Validates descriptor dimensions, row padding, ink/mask overlap and",
            "// the total byte budget; called by the emulator smoke test.",
            "bool sprites_self_check(void);",
            "",
        ]
    )
    (ROOT / "src" / "render" / "sprites.h").write_text("\n".join(hdr))

    # src/render/sprites.c - packed arrays, descriptors, tables and self-check.
    src = [
        "// Generated by tools/gen_sprites.py - do not edit by hand.",
        "//",
        "// Packed 3-level sprite data (ink[] + mask[]), descriptors and the fish",
        "// lookup tables. Sprite art lives in docs/ui-research/01-sprites/fish/",
        "// (fish frames) and tools/gen_sprites.py (world props and icons).",
        '#include "sprites.h"',
        "",
    ]
    for name, rows in sprites:
        w, h = len(rows[0]), len(rows)
        rb = (w + 7) // 8
        ink, mask = pack(rows)
        src.append(f"// {name} ({w}x{h}, {2 * h * rb} B)")
        for row in rows:
            src.append(f"//   {row}")
        emit_bytes(src, f"INK_{name}", ink)
        emit_bytes(src, f"MASK_{name}", mask)
        src.append(f"const Spr {c_name(name)} = {{{w}, {h}, {rb}, INK_{name}, MASK_{name}}};")
        src.append("")

    src.append("const Spr* const SPR_FISH[FISH_SPECIES_COUNT][2][2] = {")
    for _, cname in SPECIES:
        src.append("    {")
        for _, suffix in SIZES:
            src.append(
                f"        {{&{c_name(cname + suffix)}, &{c_name(cname + suffix + '_F2')}}},"
            )
        src.append("    },")
    src.append("};")
    src.append("")
    src.append("const Spr* const SPR_FISH_O[FISH_SPECIES_COUNT] = {")
    for _, cname in SPECIES:
        src.append(f"    &{c_name(cname + '_O')},")
    src.append("};")
    src.append("")
    src.append("const Spr* const SPR_ALL[] = {")
    names = [name for name, *_ in report]
    for i in range(0, len(names), 4):
        src.append("    " + ", ".join("&" + c_name(n) for n in names[i : i + 4]) + ",")
    src.append("};")
    src.append(f"const uint16_t SPR_ALL_COUNT = {len(names)}u;")
    src.append("")
    src.extend(
        [
            "bool sprites_self_check(void) {",
            "    if(SPR_ALL_COUNT != 75u) return false;",
            "    uint32_t total = 0;",
            "    for(uint16_t i = 0; i < SPR_ALL_COUNT; i++) {",
            "        const Spr* s = SPR_ALL[i];",
            "        if(!s || !s->ink || !s->mask) return false;",
            "        if(s->w == 0 || s->h == 0) return false;",
            "        if(s->rb != (uint8_t)((s->w + 7u) / 8u)) return false;",
            "        total += 2u * (uint32_t)s->h * (uint32_t)s->rb;",
            "        uint8_t used = (uint8_t)(s->w & 7u);",
            "        uint8_t keep = used ? (uint8_t)((1u << used) - 1u) : 0xFFu;",
            "        for(uint16_t r = 0; r < s->h; r++) {",
            "            for(uint16_t b = 0; b < s->rb; b++) {",
            "                uint16_t idx = (uint16_t)(r * s->rb + b);",
            "                if(s->ink[idx] & s->mask[idx]) return false;",
            "                if(b == s->rb - 1u &&",
            "                   ((s->ink[idx] | s->mask[idx]) & (uint8_t)~keep)) {",
            "                    return false;",
            "                }",
            "            }",
            "        }",
            "    }",
            "    if(total != SPR_ALL_BYTES) return false;",
            "    for(uint8_t sp = 0; sp < FISH_SPECIES_COUNT; sp++) {",
            "        if(!SPR_FISH_O[sp]) return false;",
            "        for(uint8_t sz = 0; sz < 2u; sz++) {",
            "            for(uint8_t fr = 0; fr < 2u; fr++) {",
            "                if(!SPR_FISH[sp][sz][fr]) return false;",
            "            }",
            "        }",
            "    }",
            "    return true;",
            "}",
        ]
    )
    (ROOT / "src" / "render" / "sprites.c").write_text("\n".join(src) + "\n")

    print(f"wrote src/render/sprites.h, src/render/sprites.c: {len(sprites)} sprites, {total_bytes} B")
    normal_names = {c + s + f for _, c in SPECIES for _, s in SIZES for _, f in FRAMES}
    normal_bytes = sum(r[4] for r in report if r[0] in normal_names and "_L" not in r[0])
    large_bytes = sum(r[4] for r in report if r[0] in normal_names and "_L" in r[0])
    outlined_bytes = sum(r[4] for r in report if r[0].endswith("_O"))
    world_bytes = sum(r[4] for r in report if r[0] in WORLD)
    icon_bytes = total_bytes - normal_bytes - large_bytes - outlined_bytes - world_bytes
    print(
        f"  fish normal {normal_bytes} B, large {large_bytes} B, "
        f"outlined {outlined_bytes} B, world {world_bytes} B, icons {icon_bytes} B"
    )


if __name__ == "__main__":
    main()
