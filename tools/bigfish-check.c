// Pocket Angler - big-fish rarity + feel proof harness (host only).
//
// Build (from the worktree root):
//   clang -std=c11 -O2 -w -I src/game -I src/render -I emu/include \
//       -I emu/shim -I emu/shim/u8g2 tools/bigfish-check.c \
//       src/game/*.c src/render/*.c emu/shim/canvas.c emu/shim/input.c \
//       emu/build/libu8g2.a -o /tmp/bigfish-check
// Run:  /tmp/bigfish-check            (full proof)
//       /tmp/bigfish-check dist       (spawn distribution + economy only)
//
// Sections:
//   (a) spawn distribution: >=20k spawns per species, old uniform rule vs new
//       top-tail rule, mean cm.
//   (b) economy: mean coins/catch old vs new (sampled + scripted trips).
//   (c) big-fish fight: burst strength / bursts deltas, time to land, and a
//       scripted human-like policy landing big fish at 16 ms and 33 ms.
//   (d) result_big set iff the cm is in the large class; bonus/sfx correct.
//   (e) save v3 is serialized: 80-byte serialization round-trips.

#include "game_internal.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define TARGET_PER_SPECIES 20000L
#define SAMPLE_SEED 1u

// ---------------------------------------------------------------------------
// Helpers
// ---------------------------------------------------------------------------

static uint32_t prng_next(uint32_t* s) {
    uint32_t x = *s;
    if(x == 0) x = 0x9E3779B9u;
    x ^= x << 13;
    x ^= x >> 17;
    x ^= x << 5;
    *s = x;
    return x;
}

static void tap(GameState* s, InputKey k) {
    game_on_input(s, k, true);
    game_on_input(s, k, false);
}

// Old spawn rule (pre-bigfish): uniform cm, large = upper half of the range.
static bool old_rule_large(const SpeciesInfo* sp, uint16_t cm) {
    return (uint32_t)cm * 2u >= (uint32_t)(sp->min_cm + sp->max_cm);
}

// Pre-bigfish base prices, so the "before" economy column is comparable even
// after the data.c table compensation.
static const uint16_t OLD_BASE[SPECIES_COUNT] = {5, 5, 5, 15, 40, 150};

// ---------------------------------------------------------------------------
// (a)+(b) Distribution and economy
// ---------------------------------------------------------------------------

typedef struct {
    long spawns;
    long new_large;
    long old_rule_on_new; // old upper-half rule applied to the new sample
    long sum_cm;
    double coins; // base value (no perfect-cast multiplier)
    long big_landed_coins; // new: includes the +25% BIG ONE bonus
} NewBucket;

typedef struct {
    long spawns;
    long large;
    long sum_cm;
    double coins;
} OldBucket;

static void report_distribution(void) {
    static NewBucket nb[SPECIES_COUNT];
    static OldBucket ob[SPECIES_COUNT];
    memset(nb, 0, sizeof(nb));
    memset(ob, 0, sizeof(ob));

    GameState s;
    game_init(&s, SAMPLE_SEED);
    long guard = 0;
    for(;;) {
        fish_populate(&s);
        for(uint8_t i = 0; i < MAX_FISH; i++) {
            const Fish* f = &s.fish[i];
            if(!f->active) continue;
            const SpeciesInfo* sp = &SPECIES[f->species];
            NewBucket* b = &nb[f->species];
            b->spawns++;
            b->sum_cm += f->cm;
            b->coins += (double)(sp->base_price + (uint32_t)f->cm * sp->cm_mult);
            if(old_rule_large(sp, f->cm)) b->old_rule_on_new++;
            if(game_fish_is_large(f->species, f->cm)) b->new_large++;
        }
        bool done = true;
        for(uint8_t k = 0; k < SPECIES_COUNT; k++) {
            if(nb[k].spawns < TARGET_PER_SPECIES) done = false;
        }
        if(done || ++guard > 100000000L) break;
    }

    // Independent old (uniform) sampler over the same species counts.
    uint32_t rng = 0xC0FFEEu;
    for(uint8_t k = 0; k < SPECIES_COUNT; k++) {
        const SpeciesInfo* sp = &SPECIES[k];
        uint32_t range = (uint32_t)(sp->max_cm - sp->min_cm) + 1u;
        OldBucket* o = &ob[k];
        o->spawns = nb[k].spawns;
        for(long i = 0; i < o->spawns; i++) {
            uint16_t cm = (uint16_t)(sp->min_cm + prng_next(&rng) % range);
            o->sum_cm += cm;
            if(old_rule_large(sp, cm)) o->large++;
            o->coins += (double)(OLD_BASE[k] + (uint32_t)cm * sp->cm_mult);
        }
    }

    // New economy includes the +25% BIG ONE bonus on landed large fish.
    double new_coins_total = 0.0;
    double new_coins_nobonus = 0.0;
    long new_large_total = 0;
    double old_coins_total = 0.0;
    long old_large_total = 0;
    long spawns_total = 0;

    printf("(a) SPAWN DISTRIBUTION (>=%ld spawns/species, seed %u)\n", TARGET_PER_SPECIES,
           SAMPLE_SEED);
    printf("  species        spawns   new_cm  old_cm  new_large%%  old_large%%  "
           "old_rule_on_new%%\n");
    for(uint8_t k = 0; k < SPECIES_COUNT; k++) {
        NewBucket* b = &nb[k];
        OldBucket* o = &ob[k];
        printf("  %-12s %8ld %7.2f %7.2f %10.3f%% %10.3f%% %15.3f%%\n",
               SPECIES[k].name,
               b->spawns,
               (double)b->sum_cm / (double)b->spawns,
               (double)o->sum_cm / (double)o->spawns,
               100.0 * (double)b->new_large / (double)b->spawns,
               100.0 * (double)o->large / (double)o->spawns,
               100.0 * (double)b->old_rule_on_new / (double)b->spawns);
        new_large_total += b->new_large;
        old_large_total += o->large;
        spawns_total += b->spawns;
        new_coins_nobonus += b->coins;
        // +25% on the large-class share (integer land_fish rounding is tiny).
        new_coins_total += b->coins + (b->coins * 0.25 * (double)b->new_large) /
                                          (double)b->spawns;
        old_coins_total += o->coins;
    }
    printf("  %-12s %8ld %7s %7s %10.3f%% %10.3f%%\n",
           "OVERALL",
           spawns_total,
           "",
           "",
           100.0 * (double)new_large_total / (double)spawns_total,
           100.0 * (double)old_large_total / (double)spawns_total);
    // Avoid an unused-but-informational warning for the no-bonus total.
    (void)new_coins_nobonus;

    printf("\n(b) ECONOMY (mean coins per catch, sampled spawns; no perfect-cast factor)\n");
    printf("  before (uniform cm, no big bonus) : %.3f coins/catch\n",
           old_coins_total / (double)spawns_total);
    printf("  after  (skewed cm + 25%% big bonus): %.3f coins/catch\n",
           new_coins_total / (double)spawns_total);
    printf("  delta                              : %+.2f%%\n",
           100.0 * (new_coins_total - old_coins_total) / old_coins_total);
}

// ---------------------------------------------------------------------------
// Scripted trips (the same policy as tools/verify-autoplay.c)
// ---------------------------------------------------------------------------

static int play_trip_gain(GameState* s, int frame_ms, int hold_ms, long* coins_out) {
    s->screen = ScreenTitle;
    tap(s, InputKeyOk);
    tap(s, InputKeyOk);
    s->dock_cursor = DockActionCast;
    tap(s, InputKeyOk);
    int caught = 0;
    for(int c = 0; c < 6; c++) {
        for(int i = 0; i < 2000 && s->screen != ScreenCast; i++) {
            game_update(s, (uint32_t)frame_ms);
        }
        if(s->screen != ScreenCast) return -1;
        game_on_input(s, InputKeyOk, true);
        int t = 0;
        while(t < hold_ms) {
            game_update(s, (uint32_t)frame_ms);
            t += frame_ms;
        }
        game_on_input(s, InputKeyOk, false);
        int bitet = -1;
        for(t = 0; t < 90000 && s->screen == ScreenWait; t += frame_ms) {
            if(s->biting && bitet < 0) bitet = t;
            if(s->biting && s->bite_age_ms >= 120) {
                game_on_input(s, InputKeyOk, true);
                game_on_input(s, InputKeyOk, false);
                break;
            }
            game_update(s, (uint32_t)frame_ms);
        }
        if(s->screen != ScreenFight) return -1;
        int fh = 520;
        for(t = 0; t < 60000 && s->screen == ScreenFight; t += frame_ms) {
            int tens = game_tension(s);
            int want = (!s->bursting && tens < fh) ? 1 : 0;
            if(want) game_on_input(s, InputKeyOk, true);
            else game_on_input(s, InputKeyOk, false);
            game_update(s, (uint32_t)frame_ms);
        }
        game_on_input(s, InputKeyOk, false);
        if(s->screen == ScreenResult) {
            if(s->result_kind == ResultCaught) caught++;
            game_update(s, (uint32_t)frame_ms);
            for(int i = 0; i < 2000 && s->result_age_ms < 400; i++) {
                game_update(s, (uint32_t)frame_ms);
            }
            tap(s, InputKeyOk);
        }
        if(s->screen == ScreenSummary) break;
    }
    (void)coins_out;
    return caught;
}

static void report_scripted_trips(void) {
    for(int frame_ms = 16; frame_ms <= 33; frame_ms += 17) {
        long coins = 0;
        int trips = 120;
        int total_caught = 0;
        for(int seed = 1; seed <= trips; seed++) {
            GameState s;
            game_init(&s, (uint32_t)seed);
            s.save.total_catches = 0;
            long before = (long)s.save.coins;
            int r = play_trip_gain(&s, frame_ms, 450, NULL);
            if(r < 0) continue;
            total_caught += r;
            coins += (long)s.save.coins - before;
        }
        printf("  scripted trips frame=%dms: %d trips, %d catches, %.2f coins/catch\n",
               frame_ms,
               trips,
               total_caught,
               total_caught ? (double)coins / (double)total_caught : 0.0);
    }
}

// ---------------------------------------------------------------------------
// (c) Big-fish fight
// ---------------------------------------------------------------------------

// Put a fish of the given species/cm on the line and hook it.
static void setup_hooked(GameState* state, uint8_t species, uint16_t cm, uint32_t seed) {
    game_init(state, seed);
    state->screen = ScreenWait;
    state->easy_first = false;
    state->biting = true;
    state->bite_fish = 0;
    state->bite_age_ms = 200;
    state->wait_fish_index = species;
    state->lure_x_milli = 64 * MILLI;
    state->lure_y_milli = 40 * MILLI;
    state->lure_age_ms = 500;
    state->lure_wet = true;
    Fish* f = &state->fish[0];
    memset(f, 0, sizeof(*f));
    f->active = 1;
    f->species = species;
    f->state = FishBite;
    f->zone = 2;
    f->dir = 1;
    f->side = 1;
    f->cm = cm;
    f->x_milli = 64 * MILLI;
    f->y_milli = 40 * MILLI;
    f->home_y_milli = f->y_milli;
    hook_fish(state);
}

// Human-like pulse policy: hold OK while calm and below the threshold, let go
// through each run (the same policy as tools/verify-autoplay.c).
static int fight_once(GameState* state, int frame_ms, int hold_threshold, int* ms_out) {
    int t = 0;
    bool pressed = false;
    while(state->screen == ScreenFight && t < 180000) {
        int tens = game_tension(state);
        bool want = (!state->bursting && tens < hold_threshold);
        if(want != pressed) {
            game_on_input(state, InputKeyOk, want);
            pressed = want;
        }
        game_update(state, (uint32_t)frame_ms);
        t += frame_ms;
    }
    game_on_input(state, InputKeyOk, false);
    if(ms_out) *ms_out = t;
    if(state->screen != ScreenResult) return -1;
    return state->result_kind == ResultCaught ? 1 : 0;
}

static void report_big_fights(void) {
    printf("\n(c) BIG-FISH FIGHT (cm = max_cm of each species, unupgraded rod/line)\n");
    printf("  species     cm  base_str  big_str  str%%   base_bursts  big_bursts\n");
    for(uint8_t sp = 0; sp < SPECIES_COUNT; sp++) {
        const SpeciesInfo* info = &SPECIES[sp];
        GameState s;
        setup_hooked(&s, sp, info->max_cm, 100u + sp);
        int32_t big_str = s.burst_strength;
        int32_t big_bursts = s.bursts_total;
        int32_t pct = info->burst_strength > 0
                          ? (big_str * 100) / (int32_t)info->burst_strength
                          : 100;
        printf("  %-10s %4u  %8u  %7d  %4d%%  %11u  %10d\n",
               info->name,
               (unsigned)info->max_cm,
               (unsigned)info->burst_strength,
               big_str,
               pct,
               (unsigned)info->bursts_to_tire,
               big_bursts);
    }

    printf("\n  catchability with the human-like pulse policy (threshold 520):\n");
    printf("  species     frame  big: caught/tried  stuck  snap/slack  avg_s\n");
    int total_ok = 0;
    int total_n = 0;
    for(int frame_ms = 16; frame_ms <= 33; frame_ms += 17) {
        for(uint8_t sp = 0; sp < SPECIES_COUNT; sp++) {
            const SpeciesInfo* info = &SPECIES[sp];
            int caught = 0, stuck = 0, tried = 0;
            int snap = 0, slack = 0;
            long sum_ms = 0;
            for(int seed = 0; seed < 8; seed++) {
                GameState s;
                setup_hooked(&s, sp, info->max_cm, 1000u + (uint32_t)seed * 7u + sp);
                int ms = 0;
                int r = fight_once(&s, frame_ms, 520, &ms);
                tried++;
                total_n++;
                if(r == 1) {
                    caught++;
                    total_ok++;
                    sum_ms += ms;
                } else {
                    stuck++;
                    if(s.result_kind == ResultSnap) snap++;
                    else if(s.result_kind == ResultSlack) slack++;
                }
            }
            printf("  %-10s  %3dms  %6d/%-4d      %5d  %5d/%-5d  %5.1f\n",
                   info->name,
                   frame_ms,
                   caught,
                   tried,
                   stuck,
                   snap,
                   slack,
                   caught ? (double)sum_ms / (double)caught / 1000.0 : 0.0);
        }
    }
    printf("  total big fish landed: %d/%d\n", total_ok, total_n);

    // Also check the fight is genuinely harder: same top fish vs a min-cm fish.
    printf("\n  top-cm vs min-cm fight length (frame 16ms, threshold 520):\n");
    for(uint8_t sp = 0; sp < SPECIES_COUNT; sp++) {
        const SpeciesInfo* info = &SPECIES[sp];
        long small_ms = 0, big_ms = 0;
        int small_ok = 0, big_ok = 0;
        for(int seed = 0; seed < 4; seed++) {
            GameState s;
            int ms = 0, r;
            setup_hooked(&s, sp, info->min_cm, 3000u + (uint32_t)seed + sp);
            r = fight_once(&s, 16, 520, &ms);
            if(r == 1) {
                small_ok++;
                small_ms += ms;
            }
            setup_hooked(&s, sp, info->max_cm, 3000u + (uint32_t)seed + sp);
            r = fight_once(&s, 16, 520, &ms);
            if(r == 1) {
                big_ok++;
                big_ms += ms;
            }
        }
        printf("  %-10s min: %d/4 landed avg %.1fs | max: %d/4 landed avg %.1fs\n",
               info->name,
               small_ok,
               small_ok ? (double)small_ms / small_ok / 1000.0 : 0.0,
               big_ok,
               big_ok ? (double)big_ms / big_ok / 1000.0 : 0.0);
    }
}

// ---------------------------------------------------------------------------
// (d) result_big / bonus / sfx
// ---------------------------------------------------------------------------

static void report_flags(void) {
    printf("\n(d) RESULT FLAGS + BIG BONUS (all cm values of every species)\n");
    long checked = 0, mismatches = 0;
    long big_count = 0, coin_mismatches = 0;
    for(uint8_t sp = 0; sp < SPECIES_COUNT; sp++) {
        const SpeciesInfo* info = &SPECIES[sp];
        for(uint16_t cm = info->min_cm; cm <= info->max_cm; cm++) {
            GameState s;
            setup_hooked(&s, sp, cm, 500u + cm);
            bool expect_big = game_fish_is_large(sp, cm);
            bool hook_big = (s.pending_sfx & GameSfxSpecial) != 0u;
            bool hook_normal = (s.pending_sfx & GameSfxHook) != 0u;
            // Force an immediate landing on the next 5 ms simulation step.
            s.distance_milli = 0;
            s.pending_sfx = 0;
            game_update(&s, 5);
            checked++;
            if(s.result_kind != ResultCaught) {
                mismatches++;
                continue;
            }
            bool got_big = s.result_big;
            if(got_big != expect_big) mismatches++;
            if(got_big) big_count++;
            uint32_t base = info->base_price + (uint32_t)cm * info->cm_mult;
            uint32_t expect_coins = expect_big ? (base * 125u) / 100u : base;
            if(s.result_coins != expect_coins) coin_mismatches++;
            // Hook cue: Special for big, Hook for normal.
            if(expect_big && !(hook_big && !hook_normal)) mismatches++;
            if(!expect_big && !(hook_normal && !hook_big)) mismatches++;
            // Landing cue is Special for big (and for first catch/new species,
            // which this fresh state always is), so only check that it is set.
            if((s.pending_sfx & (GameSfxLanded | GameSfxSpecial)) == 0u) mismatches++;
        }
    }
    printf("  cm values checked: %ld (large: %ld), flag/cue mismatches: %ld, "
           "coin mismatches: %ld\n",
           checked,
           big_count,
           mismatches,
           coin_mismatches);

    // A big fish that breaks off must clear result_big.
    GameState s;
    const SpeciesInfo* info = &SPECIES[SPECIES_COUNT - 1];
    setup_hooked(&s, (uint8_t)(SPECIES_COUNT - 1), info->max_cm, 9001u);
    s.tension_milli = 1000 * MILLI;
    s.holding = true;
    s.pay_line = false;
    for(int t = 0; t < 600 && s.screen == ScreenFight; t += 5) game_update(&s, 5);
    printf("  big fish snap clears result_big: %s (kind=%d)\n",
           (s.result_kind == ResultSnap && !s.result_big) ? "OK" : "FAIL",
           (int)s.result_kind);
}

// ---------------------------------------------------------------------------
// (e) Save format
// ---------------------------------------------------------------------------

static void report_save(void) {
    printf("\n(e) SAVE FORMAT\n");
    printf("  SAVE_VERSION=%u SAVE_BYTES=%u sizeof(SaveData)=%zu sizeof(SpeciesInfo)=%zu\n",
           (unsigned)SAVE_VERSION,
           (unsigned)SAVE_BYTES,
           sizeof(SaveData),
           sizeof(SpeciesInfo));
    SaveData in;
    save_defaults(&in);
    in.coins = 12345;
    in.best_trip = 777;
    in.best_cm = 88;
    in.total_casts = 42;
    in.total_catches = 9;
    in.seen_mask = 0x2Au;
    for(uint8_t i = 0; i < SPECIES_COUNT; i++) {
        in.species_best_cm[i] = (uint16_t)(20 + i);
        in.species_caught[i] = (uint16_t)(i + 1);
    }
    uint8_t buf[SAVE_BYTES + 8];
    size_t n = save_serialize(&in, 7, buf);
    SaveData out;
    uint16_t gen = 0;
    bool ok = save_parse(buf, n, &out, &gen);
    bool fields = ok && gen == 7 && out.coins == in.coins && out.best_trip == in.best_trip &&
                  out.best_cm == in.best_cm && out.total_casts == in.total_casts &&
                  out.total_catches == in.total_catches && out.seen_mask == in.seen_mask &&
                  memcmp(out.species_best_cm, in.species_best_cm, sizeof(in.species_best_cm)) == 0 &&
                  memcmp(out.species_caught, in.species_caught, sizeof(in.species_caught)) == 0;
    printf("  serialized bytes: %zu (expect %u), magic=%c%c%c%c version=%u, "
           "round-trip=%s\n",
           n,
           (unsigned)SAVE_BYTES,
           buf[0], buf[1], buf[2], buf[3],
           (unsigned)buf[4],
           (n == SAVE_BYTES && SAVE_VERSION == 3u && fields) ? "OK" : "FAIL");
}

// ---------------------------------------------------------------------------

int main(int argc, char** argv) {
    bool dist_only = argc > 1 && strcmp(argv[1], "dist") == 0;
    report_distribution();
    if(!dist_only && argc > 1 && strcmp(argv[1], "noTrips") == 0) return 0;
    printf("\n(b2) SCRIPTED TRIPS (same policy as tools/verify-autoplay.c)\n");
    report_scripted_trips();
    if(dist_only || (argc > 1 && strcmp(argv[1], "noFight") == 0)) return 0;
    report_big_fights();
    report_flags();
    report_save();
    return 0;
}
