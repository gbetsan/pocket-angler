#define _GNU_SOURCE
#include "furi.h"
#include "gui/gui.h"
#include "notification/notification.h"
#include "game.h"
#include "canvas_host.h"
#include <pthread.h>
#include <stdio.h>
#include <unistd.h>
#include <string.h>
#include <stdlib.h>

extern uint32_t g_now;
extern pthread_mutex_t g_clock_mu;
extern pthread_cond_t g_clock_cv;
extern ViewPort* g_vp;
extern volatile int g_vp_ready;
extern int g_sfx_calls, g_sfx_total_ms, g_put_dropped;
extern volatile int g_hold_main;
void mock_clock_advance(uint32_t ms);
void mock_release_main(void);
int32_t pocket_angler_app(void* p);

static GameState* G(void) { return (GameState*)g_vp->draw_ctx; }
static Canvas g_canvas;
static int g_draw_on = 0;
static void draw_frame(void) { if(g_draw_on) g_vp->draw_cb(&g_canvas, g_vp->draw_ctx); }

static void adv(uint32_t ms) {
    /* Advance in 1ms steps so the main thread's frame loop sees every tick. */
    for(uint32_t i = 0; i < ms; i++) {
        mock_clock_advance(1);
        usleep(300);
        if(g_draw_on && (i % 33) == 0) draw_frame();
    }
}

static void key(InputKey k, bool down) {
    InputEvent ev;
    memset(&ev, 0, sizeof(ev));
    ev.key = k;
    ev.type = down ? InputTypePress : InputTypeRelease;
    g_vp->input_cb(&ev, g_vp->input_ctx);
    usleep(1500);
}
static void tap(InputKey k) {
    key(k, true);
    /* device: Short is emitted immediately before Release on a quick tap */
    InputEvent ev; memset(&ev, 0, sizeof(ev)); ev.key = k; ev.type = InputTypeShort;
    g_vp->input_cb(&ev, g_vp->input_ctx);
    key(k, false);
}
static void wait_screen(Screen s, int timeout_ms) {
    for(int t = 0; t < timeout_ms && g_vp_ready; t++) {
        if(G()->screen == s) return;
        adv(1);
    }
}

/* Send one device tap: Press, Short, Release. */
static void device_tap(InputKey k) {
    InputEvent ev; memset(&ev, 0, sizeof(ev)); ev.key = k; ev.type = InputTypePress;
    g_vp->input_cb(&ev, g_vp->input_ctx);
    ev.type = InputTypeShort;
    g_vp->input_cb(&ev, g_vp->input_ctx);
    ev.type = InputTypeRelease;
    g_vp->input_cb(&ev, g_vp->input_ctx);
}

/* Hold a key for `ms` like the input service: Press, Long @300ms, Repeat every
 * 150ms, Release. */
static void device_hold(InputKey k, int ms) {
    InputEvent ev; memset(&ev, 0, sizeof(ev)); ev.key = k; ev.type = InputTypePress;
    g_vp->input_cb(&ev, g_vp->input_ctx);
    for(int t = 300; t < ms; t += 150) {
        ev.type = t == 300 ? InputTypeLong : InputTypeRepeat;
        g_vp->input_cb(&ev, g_vp->input_ctx);
    }
    ev.type = InputTypeRelease;
    g_vp->input_cb(&ev, g_vp->input_ctx);
}

/* Hold the app thread (so it cannot drain the input queue), push a realistic
 * burst of device events, then release and report how many puts were dropped. */
static int mode_queue(void) {
    g_hold_main = 1;
    for(int i = 0; i < 5; i++) device_tap(InputKeyOk);       /* 15 events */
    device_hold(InputKeyOk, 900);                            /* 6 events */
    int dropped = g_put_dropped;
    mock_release_main();
    printf("queue: device events pushed=21 dropped=%d\n", dropped);
    return dropped ? 1 : 0;
}

int main(int argc, char** argv) {
    int queue_mode = (argc > 1 && strcmp(argv[1], "--queue") == 0);
    pthread_t th;
    pthread_create(&th, NULL, (void*(*)(void*))pocket_angler_app, NULL);
    for(int i = 0; i < 500 && !g_vp_ready; i++) usleep(1000);
    if(!g_vp_ready) { printf("viewport never ready\n"); return 1; }

    if(queue_mode) return mode_queue();

    canvas_host_init(&g_canvas);
    g_draw_on = 1;
    draw_frame();
    wait_screen(ScreenTitle, 1000);
    printf("start screen=%d\n", G()->screen);
    adv(50);
    tap(InputKeyOk);      /* title -> mode */
    wait_screen(ScreenModeSelect, 1000);
    adv(50);
    tap(InputKeyOk);      /* mode -> dock */
    wait_screen(ScreenDock, 1000);
    adv(50);
    tap(InputKeyOk);      /* dock: start trip -> cast */
    wait_screen(ScreenCast, 1000);
    printf("cast screen=%d\n", G()->screen);

    /* cast: hold OK 500 ms */
    key(InputKeyOk, true);
    adv(500);
    key(InputKeyOk, false);
    wait_screen(ScreenWait, 1000);
    printf("after cast: screen=%d float_x=%d power=%d perfect=%d\n", G()->screen, G()->float_x,
           game_power(G()), G()->cast_perfect);

    /* wait for bite; strike once past the 120 ms lockout */
    int bitet = -1;
    for(int t = 0; t < 60000 && G()->screen == ScreenWait; t++) {
        if(G()->biting && bitet < 0) {
            bitet = t;
            printf("bite at t=%dms age=%d window=%d\n", t, G()->bite_age_ms, G()->bite_window_ms);
        }
        if(G()->biting && G()->bite_age_ms >= 120) {
            printf("strike: age=%d window=%d -> ", G()->bite_age_ms, G()->bite_window_ms);
            tap(InputKeyOk);
            printf("screen=%d\n", G()->screen);
            break;
        }
        adv(33);
    }
    if(G()->screen != ScreenFight) { printf("NO HOOK screen=%d\n", G()->screen); return 0; }

    /* fight: hold OK while tension < 520, let go when higher or during bursts */
    bool holding = false;
    int t = 0;
    for(; t < 60000 && G()->screen == ScreenFight; t += 33) {
        int tens = game_tension(G());
        bool want = G()->bursting ? false : (tens < 520);
        if(want != holding) {
            holding = want;
            key(InputKeyOk, holding);
        }
        adv(33);
    }
    printf("fight end screen=%d result=%d time=%dms tension=%d dist=%d\n", G()->screen, G()->result_kind, t,
           game_tension(G()), game_distance(G()));
    printf("sfx calls=%d total_ms=%d\n", g_sfx_calls, g_sfx_total_ms);
    int caught = (G()->screen == ScreenResult && G()->result_kind == ResultCaught);
    printf("%s\n", caught ? "CAUGHT" : "NOT CAUGHT");
    return caught ? 0 : 2;
}
