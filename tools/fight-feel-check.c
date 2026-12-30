// Pocket Angler - fight-feel harness (host only).
//
// Drives the real hook_fish / fight_update through game_update with a fish of
// a chosen species/cm placed at a chosen world hook spot. Measures:
//   (a) one continuous hold on rod L3 + line L3 against small fish,
//   (b) big top-tail fish cannot be held through; big vs small pulse time,
//   (c) top-tail vs bottom-quartile fights of the same species,
//   (d) far-deep vs near-shallow start distance and fight time,
//   (e) a human-like pulse policy on every species/size at 16 and 33 ms,
//   (f) the easy-first guaranteed first catch.
//
// Build (current tree):
//   clang -std=c11 -O2 -w -I src/game -I src/render -I emu/include \
//       -I emu/shim -I emu/shim/u8g2 tools/fight-feel-check.c \
//       src/game/*.c src/render/*.c emu/shim/canvas.c emu/shim/input.c \
//       emu/build/libu8g2.a -o /tmp/fight-feel-check
// Build (base tree 5328d60, for before/after): add -DFIGHT_FEEL_BASE.
//
// The harness avoids the fields added by the fight-feel change so the same
// file compiles against both trees.
#include "game_internal.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static void tap(GameState* s, InputKey k) {
    game_on_input(s, k, true);
    game_on_input(s, k, false);
}

// Place a fish of `species`/`cm` on the lure at (rod tip + rel_x, depth) and
// hook it. `rod`/`line` set the save upgrades. `easy_first` simulates the
// first cast of a fresh save.
static void setup_fight(GameState* s,
                        uint8_t species,
                        uint16_t cm,
                        int rod,
                        int line,
                        int32_t rel_x,
                        int32_t depth,
                        uint32_t seed,
                        int easy_first) {
    game_init(s, seed);
    s->save.rod_level = (uint8_t)rod;
    s->save.line_level = (uint8_t)line;
    s->save.total_catches = easy_first ? 0u : 50u;
    s->easy_first = easy_first != 0;
    s->screen = ScreenWait;
    s->biting = true;
    s->bite_fish = 0;
    s->bite_age_ms = 200;
    s->wait_fish_index = species;
    s->lure_wet = true;
    s->lure_age_ms = 5000;
    int32_t tip_x = game_rod_tip_x(s);
    int32_t hx = tip_x + rel_x;
    s->lure_x_milli = hx * MILLI;
    s->lure_y_milli = depth * MILLI;
    s->lure_vx_milli = 0;
    s->lure_vy_milli = 0;
    Fish* f = &s->fish[0];
    memset(f, 0, sizeof(*f));
    f->active = 1;
    f->species = species;
    f->state = FishBite;
    f->zone = 0;
    f->dir = 1;
    f->side = 1;
    f->cm = cm;
    f->x_milli = hx * MILLI;
    f->y_milli = depth * MILLI;
    f->home_y_milli = f->y_milli;
    f->nibbles_left = -1;
    hook_fish(s);
}

enum { PolicyHold = 0, PolicyPulse = 1 };

// Run the fight to its result. PolicyHold = OK held from the strike onward.
// PolicyPulse = human-like: hold OK while calm and tension below `threshold`;
// release through each run (and whenever the gauge nears the snap line).
// Returns 1 landed, 0 lost, -1 still fighting after max_ms.
static int fight_run(GameState* s, int frame_ms, int policy, int threshold, int* ms_out, int max_ms) {
    int t = 0;
    if(policy == PolicyHold) {
        game_on_input(s, InputKeyOk, true);
    }
    while(s->screen == ScreenFight && t < max_ms) {
        if(policy == PolicyPulse) {
            int tens = (int)game_tension(s);
            bool want = !s->bursting && tens < threshold;
            game_on_input(s, InputKeyOk, want);
        }
        game_update(s, (uint32_t)frame_ms);
        t += frame_ms;
    }
    game_on_input(s, InputKeyOk, false);
    if(ms_out) *ms_out = t;
    if(s->screen != ScreenResult) return -1;
    return s->result_kind == ResultCaught ? 1 : 0;
}

// Measure the calm hold rate, the tired hold rate and the reel speed (px/s)
// by holding a no-burst fish for 300 ms at dt 16. Ratios only; the absolute
// distance is overridden so the fish cannot land during the measurement.
static void measure_rates(GameState* s, int* hold_calm, int* hold_tired, int* reel) {
    GameState saved = *s;
    int32_t start_t = 350 * MILLI;
    int32_t start_d = 900 * MILLI;
    const int dt = 16;
    const int steps = 20; // 320 ms
    *s = saved;
    s->bursts_left = 1;
    s->bursting = false;
    s->telegraph = false;
    s->telegraph_cued = false;
    s->burst_phase_ms = 0;
    s->burst_period_ms = 1000000;
    s->tension_milli = start_t;
    s->distance_milli = start_d;
    s->holding = true;
    s->pay_line = false;
    for(int i = 0; i < steps; i++) game_update(s, dt);
    *hold_calm = (s->tension_milli - start_t) / (dt * steps);
    *reel = (start_d - s->distance_milli) / (dt * steps);

    *s = saved;
    s->bursts_left = 0;
    s->bursting = false;
    s->telegraph = false;
    s->telegraph_cued = false;
    s->burst_phase_ms = 0;
    s->burst_period_ms = 1000000;
    s->tension_milli = start_t;
    s->distance_milli = start_d;
    s->holding = true;
    s->pay_line = false;
    for(int i = 0; i < steps; i++) game_update(s, dt);
    *hold_tired = (s->tension_milli - start_t) / (dt * steps);

    *s = saved;
}

// ---------------------------------------------------------------------------
// (a) one continuous hold on L3 against small fish
// ---------------------------------------------------------------------------

static void report_hold_small(void) {
    printf("(a) CONTINUOUS HOLD ON ROD L3 + LINE L3 (no release, no Down)\n");
    printf("  hook spots: near(rel_x=20,depth=32) and mid(rel_x=35,depth=42)\n");
    printf("  species      cm-range     frame  casts  landed  rate     snap  slack  stuck\n");
    static const uint8_t small_sp[] = {0, 1, 2};
    for(int si = 0; si < 3; si++) {
        uint8_t sp = small_sp[si];
        const SpeciesInfo* info = &SPECIES[sp];
        int ncm;
        uint16_t cm0 = info->min_cm;
        if(sp == 0) {
            ncm = (int)(info->max_cm - info->min_cm) + 1; // MINNOW: every cm
        } else {
            uint32_t range = (uint32_t)(info->max_cm - info->min_cm) + 1u;
            ncm = (int)((range + 2u) / 3u); // bottom third of the cm range
        }
        uint16_t cm1 = (uint16_t)(cm0 + ncm - 1);
        static const int frames[2] = {16, 33};
        for(int fi = 0; fi < 2; fi++) {
            int frame = frames[fi];
            int casts = 0, landed = 0, snap = 0, slack = 0, stuck = 0;
            for(int ci = 0; ci < ncm; ci++) {
                uint16_t cm = (uint16_t)(cm0 + ci);
                for(int seed = 0; seed < 30; seed++) {
                    for(int spot = 0; spot < 2; spot++) {
                        GameState s;
                        int32_t rel_x = spot == 0 ? 20 : 35;
                        int32_t depth = spot == 0 ? 32 : 42;
                        setup_fight(&s, sp, cm, 3, 3, rel_x, depth,
                                    1000u + (uint32_t)seed * 17u + (uint32_t)ci, 0);
                        int ms = 0;
                        int r = fight_run(&s, frame, PolicyHold, 520, &ms, 90000);
                        casts++;
                        if(r == 1) landed++;
                        else if(r == 0) {
                            if(s.result_kind == ResultSnap) snap++;
                            else slack++;
                        } else stuck++;
                    }
                }
            }
            printf("  %-10s %4u..%-4u  %3dms  %5d  %6d  %5.1f%%  %4d  %5d  %5d\n",
                   info->name, (unsigned)cm0, (unsigned)cm1, frame, casts, landed,
                   100.0 * (double)landed / (double)casts, snap, slack, stuck);
        }
    }
    printf("\n");
}

// ---------------------------------------------------------------------------
// (b) big fish cannot be held through; pulse time big vs small
// ---------------------------------------------------------------------------

static void report_big(void) {
    printf("(b) BIG (top-tail) FISH ON ROD L3 + LINE L3\n");
    printf("  continuous hold must fail; pulse (threshold 520) must land:\n");
    printf("  species     cm  hold_result  pulse_landed/tried  mean_s  snap  slack\n");
    static const uint8_t bigs[] = {3, 4}; // PIKE, CATFISH
    for(int bi = 0; bi < 2; bi++) {
        uint8_t sp = bigs[bi];
        const SpeciesInfo* info = &SPECIES[sp];
        uint16_t cm = info->max_cm;
        int hold_landed = 0, hold_casts = 0;
        for(int seed = 0; seed < 8; seed++) {
            GameState s;
            setup_fight(&s, sp, cm, 3, 3, 35, 42, 200u + (uint32_t)seed, 0);
            int ms = 0;
            if(fight_run(&s, 16, PolicyHold, 520, &ms, 90000) == 1) hold_landed++;
            hold_casts++;
        }
        int landed = 0, tried = 0, snap = 0, slack = 0;
        long sum_ms = 0;
        for(int seed = 0; seed < 8; seed++) {
            GameState s;
            setup_fight(&s, sp, cm, 3, 3, 35, 42, 200u + (uint32_t)seed, 0);
            int ms = 0;
            int r = fight_run(&s, 16, PolicyPulse, 520, &ms, 120000);
            tried++;
            if(r == 1) {
                landed++;
                sum_ms += ms;
            } else if(r == 0) {
                if(s.result_kind == ResultSnap) snap++;
                else slack++;
            }
        }
        printf("  %-10s %4u  %2d/%d landed   %2d/%-2d               %5.1f  %4d  %5d\n",
               info->name, (unsigned)cm, hold_landed, hold_casts, landed, tried,
               landed ? (double)sum_ms / landed / 1000.0 : 0.0, snap, slack);
    }

    // Small reference (MINNOW @ max_cm) pulse time on the same spot.
    {
        int landed = 0, tried = 0;
        long sum_ms = 0;
        for(int seed = 0; seed < 8; seed++) {
            GameState s;
            setup_fight(&s, 0, SPECIES[0].max_cm, 3, 3, 35, 42, 200u + (uint32_t)seed, 0);
            int ms = 0;
            int r = fight_run(&s, 16, PolicyPulse, 520, &ms, 120000);
            tried++;
            if(r == 1) {
                landed++;
                sum_ms += ms;
            }
        }
        printf("  reference small: MINNOW @ max_cm pulse %d/%d, mean %.2fs\n",
               landed, tried, landed ? (double)sum_ms / landed / 1000.0 : 0.0);
    }
    printf("\n");
}

// ---------------------------------------------------------------------------
// (c) top-tail vs bottom-quartile same species
// ---------------------------------------------------------------------------

static void report_size(void) {
    printf("(c) TOP-TAIL cm vs BOTTOM-QUARTILE cm (L3, pulse threshold 520, spot mid)\n");
    printf("  species     cm   power  hold/s  tired/s  reel_px/s  burst_str  bursts  mean_s  landed\n");
    for(uint8_t sp = 0; sp < SPECIES_COUNT; sp++) {
        const SpeciesInfo* info = &SPECIES[sp];
        uint32_t range = (uint32_t)(info->max_cm - info->min_cm);
        uint16_t cms[2] = {
            (uint16_t)(info->min_cm + (range / 4u)), // bottom quartile
            info->max_cm, // top tail
        };
        for(int k = 0; k < 2; k++) {
            GameState s;
            setup_fight(&s, sp, cms[k], 3, 3, 35, 42, 300u + (uint32_t)sp * 3u + (uint32_t)k, 0);
            int hc = 0, ht = 0, reel = 0;
            int32_t burst_str = s.burst_strength;
            int32_t bursts = s.bursts_total;
            measure_rates(&s, &hc, &ht, &reel);
            int landed = 0, tried = 0;
            long sum_ms = 0;
            for(int seed = 0; seed < 8; seed++) {
                GameState g;
                setup_fight(&g, sp, cms[k], 3, 3, 35, 42, 300u + (uint32_t)seed, 0);
                int ms = 0;
                int r = fight_run(&g, 16, PolicyPulse, 520, &ms, 120000);
                tried++;
                if(r == 1) {
                    landed++;
                    sum_ms += ms;
                }
            }
            printf("  %-10s %4u  %5d  %6d  %7d  %9d  %9d  %6d  %6.2f  %d/%d\n",
                   info->name, (unsigned)cms[k],
#ifdef FIGHT_FEEL_BASE
                   0,
#else
                   (int)s.fish_power_pct,
#endif
                   hc, ht, reel, burst_str, (int)bursts,
                   landed ? (double)sum_ms / landed / 1000.0 : 0.0, landed, tried);
        }
    }
    printf("\n");
}

// ---------------------------------------------------------------------------
// (d) far-deep vs near-shallow cast
// ---------------------------------------------------------------------------

static void report_distance(void) {
    printf("(d) NEAR-SHALLOW vs FAR-DEEP HOOK (PERCH mid cm, L3, pulse threshold 520)\n");
    printf("  spot           rel_x depth  start_dist  mean_s  ratio  landed\n");
    const SpeciesInfo* info = &SPECIES[1];
    uint16_t cm = (uint16_t)((info->min_cm + info->max_cm) / 2);
    static const int32_t rels[2] = {20, 60};
    static const int32_t depths[2] = {32, 51};
    static const char* names[2] = {"near-shallow", "far-deep"};
    double mean_s[2] = {0, 0};
    for(int k = 0; k < 2; k++) {
        int landed = 0, tried = 0;
        long sum_ms = 0;
        int32_t start_dist = 0;
        for(int seed = 0; seed < 16; seed++) {
            GameState s;
            setup_fight(&s, 1, cm, 3, 3, rels[k], depths[k], 400u + (uint32_t)seed, 0);
            if(seed == 0) start_dist = game_distance(&s);
            int ms = 0;
            int r = fight_run(&s, 16, PolicyPulse, 520, &ms, 120000);
            tried++;
            if(r == 1) {
                landed++;
                sum_ms += ms;
            }
        }
        mean_s[k] = landed ? (double)sum_ms / landed / 1000.0 : 0.0;
        printf("  %-13s  %5d %4d  %10d  %6.2f        %d/%d\n",
               names[k], (int)rels[k], (int)depths[k], (int)start_dist, mean_s[k], landed, tried);
    }
    printf("  far/near duration ratio: %.2fx\n\n", mean_s[0] > 0 ? mean_s[1] / mean_s[0] : 0.0);
}

// ---------------------------------------------------------------------------
// (e) human-like pulse policy sweep
// ---------------------------------------------------------------------------

static void report_pulse_all(int threshold) {
    printf("(e) PULSE POLICY SWEEP (threshold %d) - every species/size\n", threshold);
    printf("  rod line frame  species     landed/tried  rate     mean_s  min_s  max_s  stuck\n");
    static const uint16_t sizes_pct[3] = {15, 50, 90}; // % of the cm range
    for(int rod = 1; rod <= 3; rod += 2) {
        for(int frame_i = 0; frame_i < 2; frame_i++) {
            int frame = frame_i == 0 ? 16 : 33;
            for(uint8_t sp = 0; sp < SPECIES_COUNT; sp++) {
                const SpeciesInfo* info = &SPECIES[sp];
                int landed = 0, tried = 0, stuck = 0;
                long sum_ms = 0;
                int min_ms = 1 << 30, max_ms = 0;
                for(int si = 0; si < 3; si++) {
                    uint16_t cm = (uint16_t)(info->min_cm +
                                             (int)((info->max_cm - info->min_cm) * sizes_pct[si] / 100));
                    for(int seed = 0; seed < 4; seed++) {
                        GameState s;
                        setup_fight(&s, sp, cm, rod, 3, 35, 42,
                                    500u + (uint32_t)seed * 13u + sp * 101u, 0);
                        int ms = 0;
                        int r = fight_run(&s, frame, PolicyPulse, threshold, &ms, 120000);
                        tried++;
                        if(r == 1) {
                            landed++;
                            sum_ms += ms;
                            if(ms < min_ms) min_ms = ms;
                            if(ms > max_ms) max_ms = ms;
                        } else if(r < 0) {
                            stuck++;
                        }
                    }
                }
                printf("  %3d %4d %4dms  %-10s  %5d/%-5d    %5.1f%%  %5.2f  %4.1f   %4.1f  %4d\n",
                       rod, 3, frame, info->name, landed, tried,
                       100.0 * (double)landed / (double)tried,
                       landed ? (double)sum_ms / landed / 1000.0 : 0.0,
                       landed ? min_ms / 1000.0 : 0.0,
                       landed ? max_ms / 1000.0 : 0.0,
                       stuck);
            }
        }
    }
    printf("\n");
}

// ---------------------------------------------------------------------------
// (f) easy first catch
// ---------------------------------------------------------------------------

static void report_easy_first(void) {
    printf("(f) EASY FIRST (fresh save, bursts_total=0), L1, mid spot\n");
    printf("  species   cm  bursts  hold_landed/tried  pulse_landed/tried  hold_s  pulse_s\n");
    static const uint8_t commons[] = {0, 1, 2};
    for(int ci = 0; ci < 3; ci++) {
        uint8_t sp = commons[ci];
        const SpeciesInfo* info = &SPECIES[sp];
        uint16_t cm = (uint16_t)((info->min_cm + info->max_cm) / 2);
        int hl = 0, pl = 0, tried = 0, bursts = -1;
        long hms = 0, pms = 0;
        for(int seed = 0; seed < 12; seed++) {
            GameState s;
            setup_fight(&s, sp, cm, 1, 1, 35, 42, 600u + (uint32_t)seed, 1);
            if(seed == 0) bursts = s.bursts_total;
            int ms = 0;
            if(fight_run(&s, 16, PolicyHold, 520, &ms, 90000) == 1) {
                hl++;
                hms += ms;
            }
            setup_fight(&s, sp, cm, 1, 1, 35, 42, 600u + (uint32_t)seed, 1);
            if(fight_run(&s, 16, PolicyPulse, 520, &ms, 90000) == 1) {
                pl++;
                pms += ms;
            }
            tried++;
        }
        printf("  %-9s %4u  %6d  %5d/%-5d         %5d/%-5d           %5.2f  %5.2f\n",
               info->name, (unsigned)cm, bursts, hl, tried, pl, tried,
               hl ? (double)hms / hl / 1000.0 : 0.0,
               pl ? (double)pms / pl / 1000.0 : 0.0);
    }
    printf("\n");
}

int main(int argc, char** argv) {
    int which = 0; // 0 = all
    if(argc > 1) which = atoi(argv[1]);
    if(which == 0 || which == 1) report_hold_small();
    if(which == 0 || which == 2) report_big();
    if(which == 0 || which == 3) report_size();
    if(which == 0 || which == 4) report_distance();
    if(which == 0 || which == 5) report_pulse_all(520);
    if(which == 0 || which == 6) report_easy_first();
    return 0;
}
