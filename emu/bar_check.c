/**
 * @file bar_check.c
 * Host check for the play top bar (rows 0..6).
 *
 * Verifies draw_play_bar() on representative play states:
 *   - no ink outside rows 0..6 (rows 7..63 stay clear)
 *   - halo pixels only clear; ink positions are identical on blank and on a
 *     pre-filled black background
 *   - coin group width and right alignment match the formatting table
 */

#include "game.h"
#include "render.h"
#include "canvas_host.h"

#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#define W 128
#define H 64
#define FRAME_BYTES (W * H / 8)

static bool ink(const uint8_t* fb, int x, int y) {
    return ((fb[(y >> 3) * W + x] >> (y & 7)) & 1u) != 0;
}

static void base_state(GameState* st, Screen screen) {
    memset(st, 0, sizeof(*st));
    st->screen = screen;
    st->save.coins = 520;
    st->save.bait_count[BaitWorm] = 3;
    st->lure_age_ms = 1000;
    st->casts_left = 5; // cast 1 of 6 for Wait/Retrieve; overridden for Cast
    st->float_x = 94;
    st->lure_line_len_milli = 60827; // line at cast length (progress 0)
}

static int check_rows(Canvas* c, const char* name) {
    const uint8_t* fb = canvas_get_buffer(c);
    for(int y = 7; y < H; y++) {
        for(int x = 0; x < W; x++) {
            if(ink(fb, x, y)) {
                fprintf(stderr, "bar_check FAIL: %s drew ink at %d,%d\n", name, x, y);
                return 1;
            }
        }
    }
    return 0;
}

static int check_state(
    Canvas* c,
    const GameState* st,
    const char* name,
    char* failure) {
    canvas_reset(c);
    draw_play_bar(c, st);
    if(check_rows(c, name) != 0) {
        snprintf(failure, 64, "rows 7..63");
        return 1;
    }
    uint8_t blank[FRAME_BYTES];
    memcpy(blank, canvas_get_buffer(c), FRAME_BYTES);

    // Pre-fill rows 0..6 black: icons/font halo may erase black but ink
    // pixels must land in exactly the same places as on blank paper.
    canvas_set_color(c, ColorBlack);
    canvas_draw_box(c, 0, 0, W, 7);
    draw_play_bar(c, st);
    const uint8_t* on_black = canvas_get_buffer(c);
    for(int y = 0; y < 7; y++) {
        for(int x = 0; x < W; x++) {
            bool was_ink = ((blank[(y >> 3) * W + x] >> (y & 7)) & 1u) != 0;
            if(was_ink && !ink(on_black, x, y)) {
                fprintf(stderr, "bar_check FAIL: %s lost ink at %d,%d on black\n", name, x, y);
                snprintf(failure, 64, "halo erased ink");
                return 1;
            }
        }
    }
    return 0;
}

static size_t coin_len(uint32_t coins) {
    if(coins < 10u) return 1;
    if(coins < 100u) return 2;
    if(coins < 1000u) return 3;
    if(coins < 10000u) return 4;
    if(coins < 1000000u) {
        uint32_t k = coins / 1000u;
        size_t n = 1;
        while(k >= 10u) {
            k /= 10u;
            n++;
        }
        return n + 1; // "12K"
    }
    return 3; // "1M+"
}

static int check_coins(Canvas* c) {
    static const uint32_t VALUES[] = {
        0u, 5u, 42u, 520u, 999u, 1250u, 9999u, 10000u, 12500u, 999999u, 1000000u};
    for(size_t i = 0; i < sizeof(VALUES) / sizeof(VALUES[0]); i++) {
        GameState st;
        base_state(&st, ScreenWait);
        st.save.coins = VALUES[i];
        canvas_reset(c);
        draw_play_bar(c, &st);
        const uint8_t* fb = canvas_get_buffer(c);
        size_t n = coin_len(VALUES[i]);
        int x0 = 124 - (int)(4u * n - 1u);
        int want_left = x0 - 7; // coin ink left edge
        int want_right = x0 + (int)(4u * n - 2u);
        bool any = false;
        int left = W;
        int right = -1;
        for(int y = 0; y < 7; y++) {
            for(int x = 95; x < W; x++) {
                if(!ink(fb, x, y)) continue;
                any = true;
                if(x < left) left = x;
                if(x > right) right = x;
            }
        }
        if(!any || left != want_left || right != want_right || right - left + 1 > 22) {
            fprintf(
                stderr,
                "bar_check FAIL: coins %lu group x=%d..%d expected %d..%d\n",
                (unsigned long)VALUES[i],
                left,
                right,
                want_left,
                want_right);
            return 1;
        }
    }
    return 0;
}

int main(void) {
    Canvas c;
    canvas_host_init(&c);
    char failure[64] = "";
    int states = 0;

    struct {
        Screen screen;
        uint8_t cast;
        bool charging;
        int32_t power;
        bool perfect;
        int32_t age;
        int32_t line_len;
    } cases[] = {
        {ScreenCast, 1, false, 0, false, 1000, 60827},
        {ScreenCast, 2, true, 200, false, 1000, 60827},
        {ScreenCast, 6, true, 500, false, 1000, 60827},
        {ScreenWait, 2, false, 0, false, 0, 60827},
        {ScreenWait, 3, false, 0, true, 1000, 60827},
        {ScreenFight, 4, false, 0, true, 1000, 60827},
        {ScreenRetrieve, 2, false, 0, false, 1000, 60827},
        {ScreenRetrieve, 5, false, 0, false, 1000, 50700},
    };
    for(size_t i = 0; i < sizeof(cases) / sizeof(cases[0]); i++) {
        GameState st;
        base_state(&st, cases[i].screen);
        if(cases[i].screen == ScreenCast) {
            st.casts_left = (uint8_t)(TRIP_CASTS + 1 - cases[i].cast);
        } else {
            st.casts_left = (uint8_t)(TRIP_CASTS - cases[i].cast);
        }
        st.cast_charging = cases[i].charging;
        st.power_milli = cases[i].power * 1000;
        st.cast_perfect = cases[i].perfect;
        st.lure_age_ms = cases[i].age;
        st.lure_line_len_milli = cases[i].line_len;
        st.now_ms = 0;
        char name[48];
        snprintf(name, sizeof(name), "state %zu", i);
        if(check_state(&c, &st, name, failure) != 0) {
            fprintf(stderr, "bar_check FAIL: %s (%s)\n", name, failure);
            return 1;
        }
        states++;
    }

    // Bait pips 0..5 and coins widths.
    for(int b = 0; b <= 5; b++) {
        GameState st;
        base_state(&st, ScreenWait);
        st.save.bait_count[BaitWorm] = (uint8_t)b;
        st.cast_perfect = true;
        char name[32];
        snprintf(name, sizeof(name), "bait %d", b);
        if(check_state(&c, &st, name, failure) != 0) {
            fprintf(stderr, "bar_check FAIL: %s (%s)\n", name, failure);
            return 1;
        }
        states++;
    }
    if(check_coins(&c) != 0) return 1;

    printf("bar_check OK: %d states, rows 7..63 clear, halo clears only, coin widths ok\n", states);
    return 0;
}
