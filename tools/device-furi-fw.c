// Faithful Flipper 1.5.1 device-pipeline player for the Pocket Angler glue.
//
// Unlike tools/device-furi-sim.c (which feeds the app's input callback
// directly with Press/Short/Release), this harness runs input through the
// firmware services: the input service's pin/press-timer state machine
// (applications/services/input/input.c), the GUI service's 8-slot input queue
// + gui_input() complementarity check + view_port input/draw callbacks
// (applications/services/gui/gui.c, view_port.c), the notification service's
// 8-slot queue and per-sequence delays, and (optionally) SD-card write
// latency in write_save().
//
// Everything is driven by the fake clock in tools/device-furi-mock.c.  The
// test thread plays the roles of input service + GUI thread + player; the
// real src/main.c runs on its own thread.
//
// Build/run via tools/device-furi-fw.sh.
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

extern pthread_mutex_t g_clock_mu;
extern pthread_cond_t g_clock_cv;
extern ViewPort* g_vp;
extern volatile int g_vp_ready;
extern int g_sfx_calls, g_sfx_total_ms, g_put_dropped;
extern volatile int g_hold_main;
int32_t pocket_angler_app(void* p);

static GameState* G(void) { return (GameState*)g_vp->draw_ctx; }
static Canvas g_canvas;
static int g_draw_on = 0;
static int g_draw_ms = 0; // simulated time spent in the GUI draw callback

static void draw_frame(void) {
    if(!g_draw_on) return;
    mock_viewport_hold();
    if(g_draw_ms > 0) {
        // Model a slow panel draw while the GUI thread holds the ViewPort
        // mutex and the app's draw_callback holds game_mutex.
        struct timespec ts = {0, (long)g_draw_ms * 1000000L};
        nanosleep(&ts, NULL);
    }
    g_vp->draw_cb(&g_canvas, g_vp->draw_ctx);
    mock_viewport_release();
}

/* Advance the fake clock by ms; drive input service, GUI service and the
 * ViewPort redraw.  Mirrors the real interleaving at 1 ms resolution. */
static void adv(uint32_t ms) {
    for(uint32_t i = 0; i < ms; i++) {
        mock_fw_advance(1); // clock +1, press timers, notification delays
        mock_gui_drain();   // GUI thread: process queued InputEvents
        usleep(200);
        if(mock_gui_draw_requested()) {
            mock_gui_clear_draw();
            draw_frame();
        }
    }
}

/* Physical button actions go through the input service state machine. */
static void press(InputKey k) { mock_input_pin(k, true); }
static void release(InputKey k) { mock_input_pin(k, false); }
static void tap(InputKey k, uint32_t hold_ms) {
    press(k);
    if(hold_ms > 0) adv(hold_ms);
    release(k);
    adv(1);
}

static void wait_screen(Screen s, int timeout_ms) {
    for(int t = 0; t < timeout_ms && g_vp_ready; t++) {
        if(G()->screen == s) return;
        adv(1);
    }
}

/* Wait until the input queue has been drained by the app (bounded). */
static void settle(int ms) { adv((uint32_t)ms); }

static int g_hold_ms = 450;
static int g_frame_draw_ms = 0;
static int g_player_delay_ms = 0;

/* Run one cast->bite->strike->fight with the device pipeline.
 * Returns: 0 caught, 1 not hooked, 2 lost/other, 3 timeout. */
static int play_one_cast(int* out_bite_t, int* out_fight_ms) {
    // cast: hold OK
    press(InputKeyOk);
    adv(100);
    if(getenv("FW_DEBUG"))
        fprintf(stderr, "dbg after press+100: screen=%d charging=%d power=%d t=%u\n",
                G()->screen, G()->cast_charging, game_power(G()), (unsigned)furi_get_tick());
    adv((uint32_t)(g_hold_ms > 100 ? g_hold_ms - 100 : 0));
    if(getenv("FW_DEBUG"))
        fprintf(stderr, "dbg before release: screen=%d charging=%d power=%d t=%u\n",
                G()->screen, G()->cast_charging, game_power(G()), (unsigned)furi_get_tick());
    release(InputKeyOk);
    adv(50);
    // wait for bite; react with g_player_delay_ms after seeing it
    int seen = -1;
    int bitet = -1;
    for(int t = 0; t < 90000 && G()->screen == ScreenWait; t++) {
        if(G()->biting && seen < 0) {
            seen = t;
            bitet = t;
        }
        if(G()->biting && G()->bite_age_ms >= 120 && seen >= 0 && t - seen >= g_player_delay_ms) {
            // strike tap (press, hold 20ms, release)
            press(InputKeyOk);
            adv(20);
            release(InputKeyOk);
            break;
        }
        adv(1);
    }
    if(out_bite_t) *out_bite_t = bitet;
    if(G()->screen != ScreenFight) return 1;
    // fight
    int t = 0;
    int holding = 0;
    for(; t < 90000 && G()->screen == ScreenFight; t++) {
        int tens = game_tension(G());
        int want = (!G()->bursting && tens < 520) ? 1 : 0;
        if(want && !holding) {
            holding = 1;
            press(InputKeyOk);
        } else if(!want && holding) {
            holding = 0;
            release(InputKeyOk);
        }
        adv(1);
    }
    if(holding) release(InputKeyOk);
    if(out_fight_ms) *out_fight_ms = t;
    if(G()->screen == ScreenResult && G()->result_kind == ResultCaught) return 0;
    return 2;
}

int main(int argc, char** argv) {
    int quiet = 0;
    int save_catches = -1;
    int mash_result = 0;
    const char* scenario = "catch";
    for(int i = 1; i < argc; i++) {
        if(strcmp(argv[i], "--quiet") == 0) quiet = 1;
        else if(strcmp(argv[i], "--mash") == 0) mash_result = 1;
        else if(strcmp(argv[i], "--save-catches") == 0 && i + 1 < argc) save_catches = atoi(argv[++i]);
        else if(strcmp(argv[i], "--hold") == 0 && i + 1 < argc) g_hold_ms = atoi(argv[++i]);
        else if(strcmp(argv[i], "--draw-ms") == 0 && i + 1 < argc) g_frame_draw_ms = atoi(argv[++i]);
        else if(strcmp(argv[i], "--player-delay") == 0 && i + 1 < argc) g_player_delay_ms = atoi(argv[++i]);
        else if(strcmp(argv[i], "--storage-ms") == 0 && i + 1 < argc) mock_set_storage_latency((uint32_t)atoi(argv[++i]));
        else if(strcmp(argv[i], "--scenario") == 0 && i + 1 < argc) scenario = argv[++i];
    }

    mock_fw_enable();
    if(g_frame_draw_ms < 0) g_frame_draw_ms = 0;
    g_draw_ms = g_frame_draw_ms;

    pthread_t th;
    pthread_create(&th, NULL, (void*(*)(void*))pocket_angler_app, NULL);
    for(int i = 0; i < 2000 && !g_vp_ready; i++) usleep(500);
    if(!g_vp_ready) { printf("viewport never ready\n"); return 1; }

    canvas_host_init(&g_canvas);
    g_draw_on = 1;
    draw_frame();
    wait_screen(ScreenTitle, 1000);
    if(!quiet) printf("start screen=%d\n", G()->screen);
    adv(50);
    tap(InputKeyOk, 20); // title -> mode
    wait_screen(ScreenModeSelect, 1000);
    adv(50);
    tap(InputKeyOk, 20); // mode -> dock
    wait_screen(ScreenDock, 1000);
    adv(50);
    tap(InputKeyOk, 20); // dock: start trip -> cast
    wait_screen(ScreenCast, 1000);
    if(save_catches >= 0) G()->save.total_catches = (uint32_t)save_catches;
    if(!quiet) printf("cast screen=%d\n", G()->screen);

    if(strcmp(scenario, "burst") == 0) {
        // App thread is held by the storage stall: push a realistic tap burst
        // through the firmware pipeline while a save blocks the app thread.
        // (The main.c save is written after a catch in the real game; here we
        // drive the same stall by setting storage latency, then synthesize a
        // catch result save via a first cast.)
        printf("scenario=burst\n");
    }

    int bitet = -1, fight_ms = 0;
    int r = play_one_cast(&bitet, &fight_ms);
    uint32_t now = furi_get_tick();
    printf("cast1 result=%d bite_t=%d fight_ms=%d screen=%d tension=%d dist=%d t=%u\n", r, bitet,
           fight_ms, G()->screen, game_tension(G()), game_distance(G()), (unsigned)now);
    if(!quiet) {
        printf("sfx calls=%d total_ms=%d\n", g_sfx_calls, g_sfx_total_ms);
    }
    mock_fw_dump_stats("fw");
    int caught = (r == 0);
    if(caught && mash_result) {
        // The catch's land_fish() set save_dirty; the app writes the save in
        // the same frame before the result screen is shown.  Mash OK while
        // that SD write is in progress (storage latency) and count what the
        // app's input queue drops.
        int dropped0 = g_put_dropped;
        for(int i = 0; i < 10; i++) {
            tap(InputKeyOk, 20);
            adv(30);
        }
        printf("mash: app_queue_dropped=%d\n", g_put_dropped - dropped0);
        mock_fw_dump_stats("fw_after_mash");
    }
    printf("%s\n", caught ? "CAUGHT" : "NOT CAUGHT");
    return caught ? 0 : 2;
}
