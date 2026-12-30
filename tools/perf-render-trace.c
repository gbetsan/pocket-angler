// Pocket Angler - deterministic rendering perf / equivalence harness.
//
// Drives the real game (game_init / game_on_input / game_update / game_draw)
// through a scripted session:
//   title -> mode select -> dock tour (cast/shop/log tabs) -> trip with six
//   casts (charge + release), waits (bites, strike), fights, results (caught or
//   lost / retrieve), and the trip summary -> back to dock.
// Every rendered 128x64 frame buffer is hashed (FNV-1a); the same harness
// compiled against two trees must produce identical hash sequences.
//
// It also counts every Canvas API call made by the renderer (wrappers in
// tools/perf-render-hooks.h are force-included into the game sources) and can
// benchmark the draw path over many frames.
//
// Usage:
//   perf-render-trace --mode trace [--seeds 1-5] [--dt 16] [--hashlog FILE]
//   perf-render-trace --mode count [--seeds 1-5] [--dt 16]
//   perf-render-trace --mode bench [--frames 200000] [--dt 16] [--reps 3]
//
// Exit code 0 on success.

#define _POSIX_C_SOURCE 200809L

#include <gui/canvas.h>
#include <input/input.h>

#include "canvas_host.h"
#include "game.h"

#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

// ---------------------------------------------------------------------------
// Canvas call wrappers (counts every call the renderer makes)
// ---------------------------------------------------------------------------

enum {
    OP_RESET = 0,
    OP_CLEAR,
    OP_SET_COLOR,
    OP_SET_FONT,
    OP_SET_BITMAP_MODE,
    OP_DOT,
    OP_BOX,
    OP_FRAME,
    OP_LINE,
    OP_CIRCLE,
    OP_DISC,
    OP_TRIANGLE,
    OP_XBM,
    OP_STR,
    OP_STR_ALIGNED,
    OP_STRING_WIDTH,
    OP_COUNT
};

static const char* const OP_NAMES[OP_COUNT] = {
    "reset",
    "clear",
    "set_color",
    "set_font",
    "set_bitmap_mode",
    "dot",
    "box",
    "frame",
    "line",
    "circle",
    "disc",
    "triangle",
    "xbm",
    "str",
    "str_aligned",
    "string_width",
};

static uint64_t g_op[OP_COUNT];
static uint64_t g_calls;
static bool g_counting;

static void hit(int op) {
    if(g_counting) {
        g_op[op]++;
        g_calls++;
    }
}

void pa_canvas_reset(Canvas* canvas) {
    hit(OP_RESET);
    canvas_reset(canvas);
}
void pa_canvas_clear(Canvas* canvas) {
    hit(OP_CLEAR);
    canvas_clear(canvas);
}
void pa_canvas_set_color(Canvas* canvas, Color color) {
    hit(OP_SET_COLOR);
    canvas_set_color(canvas, color);
}
void pa_canvas_set_font(Canvas* canvas, Font font) {
    hit(OP_SET_FONT);
    canvas_set_font(canvas, font);
}
void pa_canvas_set_bitmap_mode(Canvas* canvas, bool alpha) {
    hit(OP_SET_BITMAP_MODE);
    canvas_set_bitmap_mode(canvas, alpha);
}
void pa_canvas_draw_dot(Canvas* canvas, int32_t x, int32_t y) {
    hit(OP_DOT);
    canvas_draw_dot(canvas, x, y);
}
void pa_canvas_draw_box(Canvas* canvas, int32_t x, int32_t y, size_t width, size_t height) {
    hit(OP_BOX);
    canvas_draw_box(canvas, x, y, width, height);
}
void pa_canvas_draw_frame(Canvas* canvas, int32_t x, int32_t y, size_t width, size_t height) {
    hit(OP_FRAME);
    canvas_draw_frame(canvas, x, y, width, height);
}
void pa_canvas_draw_line(Canvas* canvas, int32_t x1, int32_t y1, int32_t x2, int32_t y2) {
    hit(OP_LINE);
    canvas_draw_line(canvas, x1, y1, x2, y2);
}
void pa_canvas_draw_circle(Canvas* canvas, int32_t x, int32_t y, size_t radius) {
    hit(OP_CIRCLE);
    canvas_draw_circle(canvas, x, y, radius);
}
void pa_canvas_draw_disc(Canvas* canvas, int32_t x, int32_t y, size_t radius) {
    hit(OP_DISC);
    canvas_draw_disc(canvas, x, y, radius);
}
void pa_canvas_draw_triangle(
    Canvas* canvas,
    int32_t x,
    int32_t y,
    size_t base,
    size_t height,
    CanvasDirection dir) {
    hit(OP_TRIANGLE);
    canvas_draw_triangle(canvas, x, y, base, height, dir);
}
void pa_canvas_draw_xbm(
    Canvas* canvas,
    int32_t x,
    int32_t y,
    size_t width,
    size_t height,
    const uint8_t* bitmap) {
    hit(OP_XBM);
    canvas_draw_xbm(canvas, x, y, width, height, bitmap);
}
void pa_canvas_draw_str(Canvas* canvas, int32_t x, int32_t y, const char* str) {
    hit(OP_STR);
    canvas_draw_str(canvas, x, y, str);
}
void pa_canvas_draw_str_aligned(
    Canvas* canvas,
    int32_t x,
    int32_t y,
    Align horizontal,
    Align vertical,
    const char* str) {
    hit(OP_STR_ALIGNED);
    canvas_draw_str_aligned(canvas, x, y, horizontal, vertical, str);
}
uint16_t pa_canvas_string_width(Canvas* canvas, const char* str) {
    hit(OP_STRING_WIDTH);
    return canvas_string_width(canvas, str);
}

// ---------------------------------------------------------------------------
// Session driver
// ---------------------------------------------------------------------------

#define MAX_SESSION_FRAMES 400000u

typedef struct {
    GameState g;
    Canvas canvas;

    const char* screen_name;
    Screen last_screen;
    bool have_last;
    uint32_t screen_frame;
    uint32_t screen_t;
    uint32_t total_t;
    uint32_t total_frames;

    bool key_down;
    InputKey key;
    bool pending_release;
    bool force_release;

    uint32_t cast_count;
    uint32_t open_cast_count;
    bool cast_started;
    uint32_t cast_press_t;
    uint32_t cast_hold_ms;

    uint32_t dock_visits;
    uint32_t summary_visits;
    uint32_t done_frames;
    bool done;

    uint32_t wait_sink_attempts;
} Session;

static void key_apply(Session* s, InputKey key, bool down) {
    if(down) {
        if(s->key_down) {
            if(s->key == key) return;
            game_on_input(&s->g, s->key, false);
            s->key_down = false;
        }
        game_on_input(&s->g, key, true);
        s->key = key;
        s->key_down = true;
    } else if(s->key_down) {
        game_on_input(&s->g, s->key, false);
        s->key_down = false;
    }
}

// One-frame tap: press now, the main loop releases it on the next frame.
static void sess_tap(Session* s, InputKey key) {
    if(s->key_down) return;
    key_apply(s, key, true);
    s->pending_release = true;
}

static const char* screen_label(Screen sc) {
    switch(sc) {
    case ScreenTitle:
        return "Title";
    case ScreenModeSelect:
        return "ModeSelect";
    case ScreenDock:
        return "Dock";
    case ScreenCast:
        return "Cast";
    case ScreenWait:
        return "Wait";
    case ScreenFight:
        return "Fight";
    case ScreenRetrieve:
        return "Retrieve";
    case ScreenResult:
        return "Result";
    case ScreenSummary:
        return "Summary";
    }
    return "?";
}

static uint32_t cast_hold_for_cast(uint32_t n) {
    // Vary the pull a little so sweet-spot / non-sweet cast paths are covered.
    static const uint32_t HOLDS[6] = {520, 360, 640, 440, 760, 300};
    return HOLDS[n % 6];
}

static void drive_inputs(Session* s, uint32_t dt) {
    (void)dt;
    switch(s->g.screen) {
    case ScreenTitle:
        if(s->screen_frame == 5) sess_tap(s, InputKeyOk);
        break;

    case ScreenModeSelect:
        if(s->screen_frame == 5) sess_tap(s, InputKeyOk);
        break;

    case ScreenDock:
        if(s->dock_visits == 1) {
            // Tour the three tabs (cast -> shop -> log -> shop -> cast), then
            // start a trip from the cast tab.
            if(s->screen_frame == 6) sess_tap(s, InputKeyRight);
            if(s->screen_frame == 12) sess_tap(s, InputKeyRight);
            if(s->screen_frame == 18) sess_tap(s, InputKeyDown);
            if(s->screen_frame == 24) sess_tap(s, InputKeyUp);
            if(s->screen_frame == 30) sess_tap(s, InputKeyLeft);
            if(s->screen_frame == 36) sess_tap(s, InputKeyLeft);
            if(s->screen_frame == 42) sess_tap(s, InputKeyOk);
        } else if(s->done_frames > 4) {
            s->done = true;
        }
        break;

    case ScreenCast:
        if(!s->cast_started) {
            if(s->screen_frame >= 3) {
                key_apply(s, InputKeyOk, true);
                s->cast_started = true;
                s->cast_press_t = s->screen_t;
                s->cast_hold_ms = cast_hold_for_cast(s->open_cast_count);
            }
        } else if(s->g.cast_charging && s->screen_t >= s->cast_press_t + s->cast_hold_ms) {
            key_apply(s, InputKeyOk, false);
            s->cast_started = false;
        } else if(!s->g.cast_charging) {
            key_apply(s, InputKeyOk, false);
            s->cast_started = false;
        }
        break;

    case ScreenWait:
        if(s->g.biting) {
            if(s->g.bite_age_ms >= 130) {
                sess_tap(s, InputKeyOk);
            }
        } else {
            // If the spot stays quiet, pay out line once to sink into a
            // deeper habitat, then eventually reel in early.
            if(s->screen_t >= 12000 && s->wait_sink_attempts == s->cast_count) {
                key_apply(s, InputKeyDown, true);
                s->wait_sink_attempts++;
                s->cast_press_t = s->screen_t; // reuse as sink start time
            } else if(s->wait_sink_attempts == s->cast_count + 1 &&
                      s->screen_t >= s->cast_press_t + 1600) {
                key_apply(s, InputKeyDown, false);
                s->cast_press_t = s->screen_t;
            }
            if(s->screen_t >= 60000 && s->g.nibble_window_ms == 0) {
                sess_tap(s, InputKeyOk); // early reel-in -> retrieve -> next cast
            }
        }
        break;

    case ScreenFight: {
        int32_t tension = game_tension(&s->g);
        // Every fourth cast deliberately lets the line go slack, so the
        // session also exercises the lost-result, retrieve and re-cast path.
        bool lose_cast = (s->open_cast_count % 4u) == 0;
        bool want_hold = !lose_cast && (tension < 620) && !s->g.bursting && !s->g.pay_line;
        if(want_hold) {
            key_apply(s, InputKeyOk, true);
        } else {
            key_apply(s, InputKeyOk, false);
        }
        break;
    }

    case ScreenResult:
        if(s->g.result_age_ms >= 420) sess_tap(s, InputKeyOk);
        break;

    case ScreenRetrieve:
        key_apply(s, InputKeyOk, true);
        break;

    case ScreenSummary:
        if(s->g.summary_age_ms >= 500) sess_tap(s, InputKeyBack);
        break;
    }
}

static void session_begin(Session* s, uint32_t seed) {
    memset(s, 0, sizeof(*s));
    canvas_host_init(&s->canvas);
    game_init(&s->g, seed);
    s->last_screen = s->g.screen;
    s->have_last = true;
    s->screen_name = screen_label(s->g.screen);
}

// Advance one frame: screen bookkeeping, inputs, update. The caller draws.
static void session_step(Session* s, uint32_t dt) {
    Screen sc = s->g.screen;
    if(!s->have_last || sc != s->last_screen) {
        s->last_screen = sc;
        s->screen_frame = 0;
        s->screen_t = 0;
        if(s->key_down) s->force_release = true;
        if(sc == ScreenCast) {
            s->cast_count++;
            s->open_cast_count++;
            s->cast_started = false;
            s->wait_sink_attempts = 0;
        }
        if(sc == ScreenDock) s->dock_visits++;
        if(sc == ScreenSummary) s->summary_visits++;
    }

    if(s->force_release || s->pending_release) {
        key_apply(s, InputKeyOk, false);
        s->pending_release = false;
        s->force_release = false;
    }

    s->screen_frame++;
    s->screen_t += dt;
    s->total_t += dt;

    // done_frames counts frames spent on the post-summary dock.
    if(sc == ScreenDock && s->dock_visits > 1) s->done_frames++;

    drive_inputs(s, dt);
    game_update(&s->g, dt);
}

static void session_render(Session* s) {
    canvas_reset(&s->canvas);
    g_calls = 0;
    memset(g_op, 0, sizeof(g_op));
    g_counting = true;
    game_draw(&s->canvas, &s->g);
    g_counting = false;
}

// ---------------------------------------------------------------------------
// Hashing
// ---------------------------------------------------------------------------

#define FNV_OFFSET 1469598103934665603ULL
#define FNV_PRIME 1099511628211ULL

static uint64_t fnv1a(const uint8_t* data, size_t len, uint64_t h) {
    for(size_t i = 0; i < len; i++) {
        h ^= data[i];
        h *= FNV_PRIME;
    }
    return h;
}

static uint64_t mix64(uint64_t a, uint64_t b) {
    uint64_t h = FNV_OFFSET;
    h = fnv1a((const uint8_t*)&a, sizeof(a), h);
    h = fnv1a((const uint8_t*)&b, sizeof(b), h);
    return h;
}

// ---------------------------------------------------------------------------
// Per-screen counters
// ---------------------------------------------------------------------------

typedef struct {
    uint64_t frames;
    uint64_t calls_sum;
    uint64_t calls_min;
    uint64_t calls_max;
    uint64_t op_sum[OP_COUNT];
    uint64_t first_frame_calls;
    uint64_t first_frame_op[OP_COUNT];
    bool have_first;
} ScreenStats;

static ScreenStats g_stats[9];

static void stats_reset(void) {
    memset(g_stats, 0, sizeof(g_stats));
    for(int i = 0; i < 9; i++) {
        g_stats[i].calls_min = UINT64_MAX;
    }
}

static void stats_add(Screen sc, uint64_t calls, const uint64_t* ops) {
    ScreenStats* st = &g_stats[(int)sc];
    st->frames++;
    st->calls_sum += calls;
    if(calls < st->calls_min) st->calls_min = calls;
    if(calls > st->calls_max) st->calls_max = calls;
    for(int i = 0; i < OP_COUNT; i++) st->op_sum[i] += ops[i];
    if(!st->have_first) {
        st->have_first = true;
        st->first_frame_calls = calls;
        memcpy(st->first_frame_op, ops, sizeof(st->first_frame_op));
    }
}

// ---------------------------------------------------------------------------
// Modes
// ---------------------------------------------------------------------------

static double now_sec(void) {
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (double)ts.tv_sec + (double)ts.tv_nsec * 1e-9;
}

// Process CPU time: immune to preemption by other host processes (the host is
// shared, so wall time for a draw-only microbenchmark is otherwise very noisy).
static double now_cpu(void) {
    struct timespec ts;
    clock_gettime(CLOCK_PROCESS_CPUTIME_ID, &ts);
    return (double)ts.tv_sec + (double)ts.tv_nsec * 1e-9;
}

static void print_digest(FILE* out, const char* mode, uint32_t seed, uint32_t dt, uint32_t frames, uint64_t digest) {
    fprintf(out, "%s seed=%u dt=%u frames=%u digest=%016llx\n",
            mode, (unsigned)seed, (unsigned)dt, (unsigned)frames,
            (unsigned long long)digest);
}

static int run_trace(uint32_t seed_first, uint32_t seed_last, uint32_t dt, const char* hashlog) {
    FILE* log = NULL;
    if(hashlog) {
        log = fopen(hashlog, "w");
        if(!log) {
            perror("hashlog");
            return 1;
        }
    }
    for(uint32_t seed = seed_first; seed <= seed_last; seed++) {
        Session s;
        session_begin(&s, seed);
        uint64_t rolling = FNV_OFFSET;
        uint32_t frames = 0;
        for(uint32_t f = 0; f < MAX_SESSION_FRAMES && !s.done; f++) {
            session_step(&s, dt);
            session_render(&s);
            const uint8_t* fb = canvas_get_buffer(&s.canvas);
            uint64_t h = fnv1a(fb, CANVAS_HOST_BUFFER_SIZE, FNV_OFFSET);
            rolling = mix64(rolling, h);
            if(log) fprintf(log, "%u %u %u %016llx\n", (unsigned)seed, (unsigned)dt,
                            (unsigned)frames, (unsigned long long)h);
            frames++;
            s.total_frames++;
        }
        if(!s.done) {
            fprintf(stderr, "trace: seed %u did not finish in %u frames (screen=%s)\n",
                    (unsigned)seed, MAX_SESSION_FRAMES, screen_label(s.g.screen));
            if(log) fclose(log);
            return 1;
        }
        print_digest(stdout, "TRACE", seed, dt, frames, rolling);
    }
    if(log) fclose(log);
    return 0;
}

static int run_count(uint32_t seed_first, uint32_t seed_last, uint32_t dt) {
    stats_reset();
    uint64_t grand_total = 0;
    uint64_t grand_frames = 0;
    for(uint32_t seed = seed_first; seed <= seed_last; seed++) {
        Session s;
        session_begin(&s, seed);
        uint32_t frames = 0;
        for(uint32_t f = 0; f < MAX_SESSION_FRAMES && !s.done; f++) {
            session_step(&s, dt);
            session_render(&s);
            stats_add(s.g.screen, g_calls, g_op);
            grand_total += g_calls;
            grand_frames++;
            frames++;
            s.total_frames++;
        }
        if(!s.done) {
            fprintf(stderr, "count: seed %u did not finish (screen=%s)\n",
                    (unsigned)seed, screen_label(s.g.screen));
            return 1;
        }
        fprintf(stdout, "SESSION seed=%u dt=%u frames=%u\n", (unsigned)seed, (unsigned)dt,
                (unsigned)frames);
    }

    fprintf(stdout, "TOTAL frames=%llu calls=%llu mean=%.2f\n",
            (unsigned long long)grand_frames, (unsigned long long)grand_total,
            grand_frames ? (double)grand_total / (double)grand_frames : 0.0);

    for(int sc = 0; sc < 9; sc++) {
        ScreenStats* st = &g_stats[sc];
        if(st->frames == 0) continue;
        fprintf(stdout,
                "SCREEN %s frames=%llu calls_min=%llu calls_mean=%.1f calls_max=%llu calls_first=%llu\n",
                screen_label((Screen)sc), (unsigned long long)st->frames,
                (unsigned long long)st->calls_min,
                (double)st->calls_sum / (double)st->frames,
                (unsigned long long)st->calls_max,
                (unsigned long long)st->first_frame_calls);
        fprintf(stdout, "  ops_first:");
        for(int i = 0; i < OP_COUNT; i++) {
            if(st->first_frame_op[i]) {
                fprintf(stdout, " %s=%llu", OP_NAMES[i],
                        (unsigned long long)st->first_frame_op[i]);
            }
        }
        fprintf(stdout, "\n  ops_total:");
        for(int i = 0; i < OP_COUNT; i++) {
            if(st->op_sum[i]) {
                fprintf(stdout, " %s=%llu", OP_NAMES[i],
                        (unsigned long long)st->op_sum[i]);
            }
        }
        fprintf(stdout, "\n");
    }
    return 0;
}

static int run_bench(uint32_t seed_first, uint32_t seed_last, uint32_t dt, uint64_t target_frames, int reps) {
    double best_cpu = 1e30;
    double best_draw_cpu = 0.0;
    double best_upd_cpu = 0.0;
    double best_total_wall = 0.0, best_draw_wall = 0.0;
    uint64_t done_frames = 0;
    for(int rep = 0; rep < reps; rep++) {
        uint64_t frames = 0;
        double t_total = 0.0;
        double t_draw = 0.0;
        double c_total = 0.0;
        double c_draw = 0.0;
        double c_upd = 0.0;
        uint32_t seed = seed_first;
        Session s;
        session_begin(&s, seed);
        while(frames < target_frames) {
            if(s.done) {
                seed++;
                if(seed > seed_last) seed = seed_first;
                session_begin(&s, seed);
            }
            double t0 = now_sec();
            double c0 = now_cpu();
            session_step(&s, dt);
            double c1 = now_cpu();
            double t1 = now_sec();
            canvas_reset(&s.canvas);
            game_draw(&s.canvas, &s.g);
            double c2 = now_cpu();
            double t2 = now_sec();
            t_draw += t2 - t1;
            t_total += t2 - t0;
            c_upd += c1 - c0;
            c_draw += c2 - c1;
            c_total += c2 - c0;
            frames++;
        }
        done_frames = frames;
        if(rep == 0 || c_total < best_cpu) {
            best_cpu = c_total;
            best_draw_cpu = c_draw;
            best_upd_cpu = c_upd;
            best_total_wall = t_total;
            best_draw_wall = t_draw;
        }
    }
    fprintf(stdout,
            "BENCH frames=%llu dt=%u reps=%d "
            "cpu_s=%.6f draw_cpu_s=%.6f update_cpu_s=%.6f "
            "total_us_per_frame=%.3f draw_us_per_frame=%.3f update_us_per_frame=%.3f "
            "wall_s=%.6f wall_draw_s=%.6f\n",
            (unsigned long long)done_frames, (unsigned)dt, reps, best_cpu, best_draw_cpu,
            best_upd_cpu, 1e6 * best_cpu / (double)done_frames,
            1e6 * best_draw_cpu / (double)done_frames,
            1e6 * best_upd_cpu / (double)done_frames, best_total_wall, best_draw_wall);
    return 0;
}

static void usage(FILE* out) {
    fprintf(out,
            "usage: perf-render-trace --mode trace|count|bench [options]\n"
            "  --seeds A-B     seed range (default 1-5)\n"
            "  --dt MS         frame dt in ms (default 16)\n"
            "  --frames N      bench: total frames to run (default 200000)\n"
            "  --reps N        bench: repetitions, best kept (default 3)\n"
            "  --hashlog FILE  trace: write per-frame hashes\n");
}

int main(int argc, char** argv) {
    const char* mode = "trace";
    uint32_t seed_first = 1, seed_last = 5;
    uint32_t dt = 16;
    uint64_t frames = 200000;
    int reps = 3;
    const char* hashlog = NULL;

    for(int i = 1; i < argc; i++) {
        if(strcmp(argv[i], "--mode") == 0 && i + 1 < argc) {
            mode = argv[++i];
        } else if(strcmp(argv[i], "--seeds") == 0 && i + 1 < argc) {
            const char* v = argv[++i];
            const char* dash = strchr(v, '-');
            if(dash) {
                seed_first = (uint32_t)strtoul(v, NULL, 0);
                seed_last = (uint32_t)strtoul(dash + 1, NULL, 0);
            } else {
                seed_first = seed_last = (uint32_t)strtoul(v, NULL, 0);
            }
        } else if(strcmp(argv[i], "--dt") == 0 && i + 1 < argc) {
            dt = (uint32_t)strtoul(argv[++i], NULL, 0);
        } else if(strcmp(argv[i], "--frames") == 0 && i + 1 < argc) {
            frames = strtoull(argv[++i], NULL, 0);
        } else if(strcmp(argv[i], "--reps") == 0 && i + 1 < argc) {
            reps = (int)strtol(argv[++i], NULL, 0);
            if(reps < 1) reps = 1;
        } else if(strcmp(argv[i], "--hashlog") == 0 && i + 1 < argc) {
            hashlog = argv[++i];
        } else if(strcmp(argv[i], "--help") == 0 || strcmp(argv[i], "-h") == 0) {
            usage(stdout);
            return 0;
        } else {
            fprintf(stderr, "unknown option %s\n", argv[i]);
            usage(stderr);
            return 2;
        }
    }

    if(strcmp(mode, "trace") == 0) {
        return run_trace(seed_first, seed_last, dt, hashlog);
    }
    if(strcmp(mode, "count") == 0) {
        return run_count(seed_first, seed_last, dt);
    }
    if(strcmp(mode, "bench") == 0) {
        return run_bench(seed_first, seed_last, dt, frames, reps);
    }
    fprintf(stderr, "unknown mode '%s'\n", mode);
    usage(stderr);
    return 2;
}
