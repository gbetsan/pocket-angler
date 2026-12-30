// Deterministic checks for Down-tap jigging in the wait phase.
//
// Build (wrap counters give the rng_next call count, see -DJIG_WRAP):
//   clang -std=c11 -O1 -g -Wall -Wextra -DJIG_WRAP -I src/game -I emu/include \
//     tools/jig-check.c src/game/game.c src/game/cast.c src/game/data.c \
//     src/game/fight.c src/game/fish.c src/game/line.c src/game/util.c \
//     src/game/save.c -Wl,--wrap=rng_next -o /tmp/jig-check && /tmp/jig-check
//
// Proves:
//   1. a Down tap in the wait hops the lure up (>= 1 px) and back, and never
//      releases the line (pay_line stays false); holding Down > 300 ms still
//      releases the line and sinks the lure;
//   2. the jig widens the notice box (60 -> 72 px) and shortens the time to
//      interest over 50 seeds (scripted fish placements);
//   3. a jig while a fish is on the lure (hovering / nibbling) spooks it with
//      the same penalty as an early strike (bait charge, 2.5 s quiet, bolts);
//   4. a tap with no fish on the lure burns no rng_next() (the jig does not
//      touch the fish rng stream).
#include "game.h"

#include <stdio.h>
#include <string.h>

// ---------------------------------------------------------------------------
// rng_next() call counter (needs -Wl,--wrap=rng_next and -DJIG_WRAP)
// ---------------------------------------------------------------------------

#ifdef JIG_WRAP
uint32_t __real_rng_next(GameState* state);
static unsigned long g_rng_calls;
uint32_t __wrap_rng_next(GameState* state) {
    g_rng_calls++;
    return __real_rng_next(state);
}
#define RNG_CALLS() g_rng_calls
#else
#define RNG_CALLS() 0UL
#endif

static int g_fail;

#define CHECK(cond, ...)         \
    do {                         \
        if(!(cond)) {            \
            printf("FAIL: ");    \
            printf(__VA_ARGS__); \
            printf("\n");        \
            g_fail = 1;          \
        }                        \
    } while(0)

// ---------------------------------------------------------------------------
// Script helpers
// ---------------------------------------------------------------------------

static void tap(GameState* s, InputKey k) {
    game_on_input(s, k, true);
    game_on_input(s, k, false);
}

static void upd(GameState* s, int ms) {
    for(int i = 0; i < ms; i += 5) game_update(s, 5);
}

// Title -> mode -> dock -> cast (OK held hold_ms) -> wait `after_ms` after the
// cast is locked. The lure lands CAST_FLIGHT_MS (320 ms) later.
static void start_wait(GameState* s, uint32_t seed, int hold_ms, int after_ms) {
    game_init(s, seed);
    s->save.total_catches = 5; // not a fresh save: no easy-first rules
    tap(s, InputKeyOk); // title -> mode select
    tap(s, InputKeyOk); // mode select -> dock
    tap(s, InputKeyOk); // dock -> start trip -> cast
    game_on_input(s, InputKeyOk, true);
    upd(s, hold_ms);
    game_on_input(s, InputKeyOk, false); // cast: ScreenWait, lure in flight
    upd(s, after_ms);
}

// A lure hanging straight under the rod tip at (34, 49), the mid habitat. With
// no velocity it stays there (a hanging weight), so every measurement below is
// a clean, repeatable pendulum around that point.
static void hang_lure_at(GameState* s, int32_t y_px) {
    s->lure_x_milli = ROD_TIP_X * 1000;
    s->lure_y_milli = y_px * 1000;
    s->lure_vx_milli = 0;
    s->lure_vy_milli = 0;
    s->lure_line_len_milli = (y_px - ROD_TIP_Y) * 1000;
    s->lure_wet = true;
    s->lure_age_ms = 5000;
    s->pay_line = false;
}

static void hang_lure(GameState* s) {
    hang_lure_at(s, 49);
}

// One cruising PERCH parked `dx` px to the right of the hanging lure.
static void place_perch(GameState* s, int32_t dx) {
    for(uint8_t i = 0; i < MAX_FISH; i++) s->fish[i].active = 0;
    Fish* f = &s->fish[0];
    memset(f, 0, sizeof(*f));
    f->active = 1;
    f->species = 1; // PERCH: near + mid
    f->state = FishCruise;
    f->zone = 1;
    f->dir = -1;
    f->cm = 20;
    f->speed = 0;
    f->x_milli = (ROD_TIP_X + dx) * 1000;
    f->home_y_milli = 49000;
    f->y_milli = 49000;
    f->bob_phase = 0;
    f->nibbles_left = -1;
}

static int hovering(const GameState* s) {
    for(uint8_t i = 0; i < MAX_FISH; i++) {
        const Fish* f = &s->fish[i];
        if(f->active && f->state == FishHover) return 1;
    }
    return 0;
}

// The scripted jigging angler: while no fish is on the lure, tap Down every
// `period` ms (a 60 ms tap, well inside JIG_TAP_MS). Returns the time the
// placed fish reaches state `want` (5 ms steps), or -1.
static int time_to_state(uint32_t seed, int32_t dx, int jig, int period, int want) {
    GameState s;
    start_wait(&s, seed, 250, 400);
    hang_lure(&s);
    place_perch(&s, dx);
    for(int t = 0; t < 30000; t += 5) {
        if(jig && !hovering(&s) && (t % period) == 0) {
            game_on_input(&s, InputKeyDown, true);
        } else if(jig && (t % period) == 60) {
            game_on_input(&s, InputKeyDown, false);
        }
        game_update(&s, 5);
        if(s.fish[0].state == want) return t;
    }
    return -1;
}

// ---------------------------------------------------------------------------
// 1. Tap = hop (no line release); hold = sink
// ---------------------------------------------------------------------------

static void test_tap_and_hold(void) {
    // 1a. Real cast: the lure is still swinging after it lands. Compare the
    // tapped run with an identical no-Down control step by step.
    GameState a;
    start_wait(&a, 7, 250, 920);
    GameState b = a;
    game_on_input(&b, InputKeyDown, true);
    int pay_line_seen = 0;
    int max_up = 0;
    int min_milli = 1 << 30;
    for(int t = 0; t < 500; t += 5) {
        if(t == 100) game_on_input(&b, InputKeyDown, false); // 100 ms tap
        game_update(&a, 5);
        game_update(&b, 5);
        if(b.pay_line) pay_line_seen = 1;
        int up = game_lure_y(&a) - game_lure_y(&b);
        if(up > max_up) max_up = up;
        if(b.lure_y_milli < min_milli) min_milli = b.lure_y_milli;
    }
    printf(
        "1a real cast tap: max_up=%dpx pay_line_ever=%d lowest_lure_y_milli=%d "
        "(surface=%d)\n",
        max_up,
        pay_line_seen,
        min_milli,
        WATER_Y * 1000);
    CHECK(max_up >= 1, "tap hop too small on a swinging lure: %d px", max_up);
    CHECK(!pay_line_seen, "a Down tap must never release the line");
    CHECK(min_milli >= WATER_Y * 1000, "the lure hopped above the waterline");

    // 1b. Hanging lure: the hop goes up 2..5 px and comes back to the same
    // height (and the fixed-length line still holds).
    GameState h;
    start_wait(&h, 7, 250, 400);
    hang_lure(&h);
    int y0 = h.lure_y_milli;
    uint32_t len0 = (uint32_t)h.lure_line_len_milli;
    int peak = y0;
    game_on_input(&h, InputKeyDown, true);
    game_on_input(&h, InputKeyDown, false);
    int pay = 0;
    for(int t = 0; t < 600; t += 5) {
        game_update(&h, 5);
        if(h.pay_line) pay = 1;
        if(h.lure_y_milli < peak) peak = h.lure_y_milli;
    }
    int hop_milli = y0 - peak;
    int back_milli = h.lure_y_milli - y0;
    printf(
        "1b tap on a hanging lure: hop=%.2fpx back_after_600ms=%.2fpx "
        "line_len %u->%u pay_line=%d\n",
        hop_milli / 1000.0,
        back_milli / 1000.0,
        (unsigned)len0,
        (unsigned)h.lure_line_len_milli,
        pay);
    CHECK(hop_milli >= 1000, "the hop must lift the lure at least 1 px (%d milli)", hop_milli);
    CHECK(hop_milli <= 5000, "the hop must stay small (<= 5 px, got %d milli)", hop_milli);
    CHECK(back_milli >= -100 && back_milli <= 100, "the lure must settle back (%d milli)", back_milli);
    CHECK(!pay, "a Down tap must never release the line");
    CHECK((uint32_t)h.lure_line_len_milli == len0, "a tap must not spool line");

    // 1c. Hold Down: 400 ms after the press the line release must be on and
    // the lure must be deeper than the untouched control.
    GameState c;
    start_wait(&c, 7, 250, 400);
    hang_lure_at(&c, 40);
    GameState d = c;
    game_on_input(&d, InputKeyDown, true);
    upd(&c, 400);
    upd(&d, 400);
    int pay_hold = d.pay_line;
    upd(&c, 500);
    upd(&d, 500);
    int deeper = game_lure_y(&d) - game_lure_y(&c);
    uint32_t len_hold = (uint32_t)d.lure_line_len_milli;
    uint32_t len_ctrl = (uint32_t)c.lure_line_len_milli;
    game_on_input(&d, InputKeyDown, false);
    upd(&d, 100);
    int pay_after_release = d.pay_line;
    printf(
        "1c hold Down: pay_line_at_400ms=%d deeper_at_900ms=%dpx line_len=%u (control %u) "
        "pay_line_after_release=%d\n",
        pay_hold,
        deeper,
        (unsigned)len_hold,
        (unsigned)len_ctrl,
        pay_after_release);
    CHECK(pay_hold, "holding Down > 300 ms must release the line");
    CHECK(deeper > 0, "holding Down must sink the lure (deeper=%d)", deeper);
    CHECK(len_hold > len_ctrl, "holding Down must spool line out");
    CHECK(!pay_after_release, "releasing Down must stop the line release");

    // 1d. Down pressed while the lure is still in the air must keep the old
    // behaviour (the line is released at once).
    GameState air;
    start_wait(&air, 7, 250, 0);
    game_on_input(&air, InputKeyDown, true);
    int pay_air = air.pay_line;
    game_on_input(&air, InputKeyDown, false);
    printf("1d in-flight Down: pay_line=%d\n", pay_air);
    CHECK(pay_air, "Down during the cast flight must still release the line");
}

// ---------------------------------------------------------------------------
// 2. The jig is an attractor: wider notice box, shorter interest timer
// ---------------------------------------------------------------------------

static void test_attract(void) {
    enum { NSEED = 50 };

    // 2a. A fish 62..71 px away: outside the normal 60 px notice box, inside
    // the jigging box (72 px).
    int hit_ctl = 0, hit_jig = 0;
    long sum_jig = 0;
    for(uint32_t seed = 1; seed <= NSEED; seed++) {
        int32_t dx = 62 + (int32_t)(seed % 10u);
        int tc = time_to_state(seed, dx, 0, 350, FishInterested);
        int tj = time_to_state(seed, dx, 1, 350, FishInterested);
        if(tc >= 0) hit_ctl++;
        if(tj >= 0) {
            hit_jig++;
            sum_jig += tj;
        }
    }
    printf(
        "2a notice box, dx=62..71 px (60 normal / 72 jig), %d seeds: noticed "
        "control %d/%d, jig %d/%d (mean %.0f ms)\n",
        NSEED,
        hit_ctl,
        NSEED,
        hit_jig,
        NSEED,
        hit_jig ? (double)sum_jig / hit_jig : -1.0);
    CHECK(hit_ctl == 0, "the control must not notice a fish 62..71 px away");
    CHECK(hit_jig == NSEED, "the jig must notice a fish up to 72 px away");

    // 2b. A fish inside the box (dx = 40): the time until it commits and
    // swims at the lure (FishApproach) is the 500..750 ms interest timer.
    // The pulse runs it 20% faster.
    long ap_ctl = 0, ap_jig = 0;
    int n_ap_ctl = 0, n_ap_jig = 0;
    long bite_ctl = 0, bite_jig = 0;
    int n_bite_ctl = 0, n_bite_jig = 0;
    for(uint32_t seed = 1; seed <= NSEED; seed++) {
        int c = time_to_state(seed, 40, 0, 250, FishApproach);
        int j = time_to_state(seed, 40, 1, 250, FishApproach);
        if(c >= 0) {
            ap_ctl += c;
            n_ap_ctl++;
        }
        if(j >= 0) {
            ap_jig += j;
            n_ap_jig++;
        }
        c = time_to_state(seed, 40, 0, 250, FishBite);
        j = time_to_state(seed, 40, 1, 250, FishBite);
        if(c >= 0) {
            bite_ctl += c;
            n_bite_ctl++;
        }
        if(j >= 0) {
            bite_jig += j;
            n_bite_jig++;
        }
    }
    double m_ap_ctl = n_ap_ctl ? (double)ap_ctl / n_ap_ctl : -1.0;
    double m_ap_jig = n_ap_jig ? (double)ap_jig / n_ap_jig : -1.0;
    double m_bite_ctl = n_bite_ctl ? (double)bite_ctl / n_bite_ctl : -1.0;
    double m_bite_jig = n_bite_jig ? (double)bite_jig / n_bite_jig : -1.0;
    printf(
        "2b interest timer, dx=40, %d seeds: time to commit (FishApproach) "
        "jig %.0f ms (n=%d) vs control %.0f ms (n=%d) = %.1f%% faster\n",
        NSEED,
        m_ap_jig,
        n_ap_jig,
        m_ap_ctl,
        n_ap_ctl,
        m_ap_ctl > 0 ? (1.0 - m_ap_jig / m_ap_ctl) * 100.0 : 0.0);
    printf(
        "2c time to the bite, dx=40: jig %.0f ms (n=%d) vs control %.0f ms "
        "(n=%d) = %.1f%% faster\n",
        m_bite_jig,
        n_bite_jig,
        m_bite_ctl,
        n_bite_ctl,
        m_bite_ctl > 0 ? (1.0 - m_bite_jig / m_bite_ctl) * 100.0 : 0.0);
    CHECK(m_ap_jig > 0 && m_ap_jig < m_ap_ctl, "the jig must shorten the interest timer");
    CHECK(m_bite_jig > 0 && m_bite_jig < m_bite_ctl, "the jig must shorten the time to the bite");
}

// ---------------------------------------------------------------------------
// 3. Jig while a fish is on the lure = spook (same penalty as an early strike)
// ---------------------------------------------------------------------------

static void test_spook(void) {
    // 3a. A fish hovering beside the lure (settling, not yet nibbling).
    GameState s;
    start_wait(&s, 11, 250, 400);
    hang_lure(&s);
    place_perch(&s, 10);
    s.save.bait_count[BaitWorm] = 3;
    s.fish[0].state = FishHover;
    s.fish[0].side = 1;
    s.fish[0].timer_ms = 5000; // still settling: no nibble window yet
    tap(&s, InputKeyDown);
    printf(
        "3a jig while hovering: fish_state=%d (FishLeaving=%d) quiet=%d bait "
        "3->%d nibble_window=%d biting=%d\n",
        s.fish[0].state,
        FishLeaving,
        s.quiet_ms,
        s.save.bait_count[BaitWorm],
        s.nibble_window_ms,
        s.biting);
    CHECK(s.fish[0].state == FishLeaving, "a jig while hovering must bolt the fish");
    CHECK(s.quiet_ms == 2500, "a jig spook must set the 2.5 s quiet (%d)", s.quiet_ms);
    CHECK(s.save.bait_count[BaitWorm] == 2, "a jig spook must cost one bait charge (%d)", s.save.bait_count[BaitWorm]);
    CHECK(!s.nibble_window_ms && !s.biting, "the focus must be cancelled");

    // 3b. A fish in its nibble window: exactly the same as an early OK.
    GameState r;
    start_wait(&r, 11, 250, 400);
    hang_lure(&r);
    place_perch(&r, 5);
    r.save.bait_count[BaitWorm] = 3;
    r.fish[0].state = FishHover;
    r.fish[0].side = 1;
    r.fish[0].timer_ms = 0;
    r.fish[0].nibbles_left = 1;
    r.nibble_window_ms = 200;
    r.nibble_anim_ms = 200;
    tap(&r, InputKeyDown);
    printf(
        "3b jig in the nibble window: fish_state=%d quiet=%d bait 3->%d "
        "nibble_window=%d nibble_anim=%d biting=%d\n",
        r.fish[0].state,
        r.quiet_ms,
        r.save.bait_count[BaitWorm],
        r.nibble_window_ms,
        r.nibble_anim_ms,
        r.biting);
    CHECK(r.fish[0].state == FishLeaving, "a jig in the nibble window must bolt the fish");
    CHECK(r.quiet_ms == 2500, "the nibble-window spook must set the 2.5 s quiet");
    CHECK(r.save.bait_count[BaitWorm] == 2, "the nibble-window spook must cost one bait charge");
    CHECK(r.nibble_window_ms == 0 && !r.biting, "the nibble must be cancelled");

    // 3c. The same jig with no fish on the lure: no spook, no quiet, no bait.
    GameState q;
    start_wait(&q, 11, 250, 400);
    hang_lure(&q);
    q.save.bait_count[BaitWorm] = 3;
    tap(&q, InputKeyDown);
    printf(
        "3c jig with no fish on it: quiet=%d bait=%d pulse=%d anim=%d\n",
        q.quiet_ms,
        q.save.bait_count[BaitWorm],
        q.jig_pulse_ms,
        q.jig_anim_ms);
    CHECK(q.quiet_ms == 0, "a jig with no fish must not quiet the spot");
    CHECK(q.save.bait_count[BaitWorm] == 3, "a jig with no fish must not cost bait");
    CHECK(q.jig_pulse_ms > 0, "the jig pulse must start");
    CHECK(q.jig_anim_ms > 0, "the jig animation must start");

    // 3d. A second tap right after a spook must not cost a second bait nor
    // re-arm the quiet timer (the fish is gone; the quiet just runs out).
    GameState w;
    start_wait(&w, 11, 250, 400);
    hang_lure(&w);
    place_perch(&w, 10);
    w.save.bait_count[BaitWorm] = 3;
    w.fish[0].state = FishHover;
    w.fish[0].side = 1;
    w.fish[0].timer_ms = 5000;
    tap(&w, InputKeyDown);
    upd(&w, 50);
    int quiet1 = w.quiet_ms;
    tap(&w, InputKeyDown);
    printf("3d jig after a spook: quiet=%d->%d bait=%d\n", quiet1, w.quiet_ms, w.save.bait_count[BaitWorm]);
    CHECK(w.quiet_ms == 2450, "quiet must simply run down (%d)", w.quiet_ms);
    CHECK(w.save.bait_count[BaitWorm] == 2, "a second tap must not cost a second bait");
}

// ---------------------------------------------------------------------------
// 4. The jig itself burns no rng_next()
// ---------------------------------------------------------------------------

static void test_rng(void) {
    GameState s;
    start_wait(&s, 5, 250, 400);
    hang_lure(&s);
    for(uint8_t i = 0; i < MAX_FISH; i++) s.fish[i].active = 0;
#ifdef JIG_WRAP
    unsigned long before = RNG_CALLS();
    tap(&s, InputKeyDown); // no fish on the lure: the hop path only
    unsigned long after_tap = RNG_CALLS();
    upd(&s, 1000);
    unsigned long after = RNG_CALLS();
    printf(
        "4 rng: tap=%lu calls, the next 1 s (no fish, quiet)=%lu calls\n",
        after_tap - before,
        after - after_tap);
    CHECK(after_tap == before, "a tap with no fish must not call rng_next");
#else
    printf("4 rng: built without -DJIG_WRAP, counters unavailable\n");
#endif
}

int main(void) {
    test_tap_and_hold();
    test_attract();
    test_spook();
    test_rng();
    if(g_fail) {
        printf("jig-check: FAILED\n");
        return 1;
    }
    printf("jig-check: all checks passed\n");
    return 0;
}
