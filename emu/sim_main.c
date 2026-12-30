/**
 * @file sim_main.c
 * Host simulator main loop for the Pocket Angler game module.
 *
 * Builds the pure game (game.c / game.h) against the Canvas/InputKey shim in
 * emu/include and emu/shim, and exposes it as a tiny line/frame protocol:
 *
 *   stdout : raw 1024-byte 1-bit frames, one after another, at ~60 Hz
 *            layout: fb[(y >> 3) * 128 + x], bit (y & 7); 1 = ink
 *   stderr : human-readable logs / errors
 *   stdin  : "key <up|down|left|right|ok|back> <down|up>" | reset | pause |
 *            resume | quit   (EOF on stdin also exits, so the dev server owns
 *            the process lifetime)
 *
 * Options:
 *   --seed N         initial seed passed to game_init()
 *   --headless N     run N frames with a fixed 16 ms dt and no stdin/stdout
 *                    frames (smoke test / batch render), then exit 0
 *   --dump-pbm FILE  write the last rendered frame as a binary PBM (P4)
 *   --help
 */

#define _POSIX_C_SOURCE 200809L

#include <gui/canvas.h>
#include <input/input.h>

#include "canvas_host.h"
#include "game.h"
#include "sprites.h"

#include <errno.h>
#include <fcntl.h>
#include <poll.h>
#include <signal.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <time.h>
#include <unistd.h>

#define SIM_FPS          60u
#define SIM_FRAME_NS     (1000000000ull / SIM_FPS)
#define SIM_MAX_DT_MS    50u /* clamp: a stalled host must not teleport the game */
#define HEADLESS_DT_MS   16u
#define FRAME_BYTES      (128u * 64u / 8u)

typedef struct {
    GameState game;
    Canvas canvas;
    uint32_t seed;
    bool running;
    bool paused;
    bool exited; /* game_on_input() asked to exit; show the exit screen */
    bool have_frame;
    uint64_t frame_ns;
    uint64_t last_update_ns;
    uint64_t next_frame_ns;
    uint8_t last_frame[FRAME_BYTES];
} Sim;

static volatile sig_atomic_t g_stop = 0;

static void on_signal(int sig) {
    (void)sig;
    g_stop = 1;
}

static uint64_t now_ns(void) {
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (uint64_t)ts.tv_sec * 1000000000ull + (uint64_t)ts.tv_nsec;
}

static uint32_t now_seconds(void) {
    return (uint32_t)time(NULL);
}

/* ------------------------------------------------------------------------- */
/* Output: raw frames on stdout, optional PBM dump                           */

static bool write_all(int fd, const uint8_t* buf, size_t len) {
    while(len > 0) {
        ssize_t n = write(fd, buf, len);
        if(n < 0) {
            if(errno == EINTR) continue;
            return false; /* EPIPE etc.: the reader went away */
        }
        buf += n;
        len -= (size_t)n;
    }
    return true;
}

static bool write_frame(Sim* sim) {
    const uint8_t* fb = canvas_get_buffer(&sim->canvas);
    if(!fb) return false;
    memcpy(sim->last_frame, fb, FRAME_BYTES);
    sim->have_frame = true;
    return write_all(STDOUT_FILENO, fb, FRAME_BYTES);
}

/* PBM P4 (binary): bit 7 of each output byte is the leftmost pixel; 1 = ink. */
static bool write_pbm(const char* path, const uint8_t* fb) {
    if(!path || !fb) return false;
    FILE* f = fopen(path, "wb");
    if(!f) {
        fprintf(stderr, "sim: cannot open %s for writing: %s\n", path, strerror(errno));
        return false;
    }
    bool ok = fprintf(f, "P4\n128 64\n") > 0;
    for(int y = 0; y < 64 && ok; y++) {
        uint8_t row[16];
        for(int xb = 0; xb < 16; xb++) {
            uint8_t v = 0;
            for(int b = 0; b < 8; b++) {
                int x = xb * 8 + b;
                int ink = (fb[(y >> 3) * 128 + x] >> (y & 7)) & 1;
                if(ink) v |= (uint8_t)(0x80u >> b);
            }
            row[xb] = v;
        }
        ok = fwrite(row, 1, sizeof(row), f) == sizeof(row);
    }
    if(fclose(f) != 0) ok = false;
    if(!ok) fprintf(stderr, "sim: failed writing %s\n", path);
    return ok;
}

static unsigned count_ink_pixels(const uint8_t* fb) {
    unsigned ink = 0;
    for(size_t i = 0; i < FRAME_BYTES; i++) {
        uint8_t v = fb[i];
        while(v) {
            ink += v & 1u;
            v >>= 1;
        }
    }
    return ink;
}

/* ------------------------------------------------------------------------- */
/* Game lifecycle                                                            */

static void reset_app(Sim* sim, uint32_t seed) {
    sim->seed = seed;
    sim->exited = false;
    memset(&sim->game, 0, sizeof(sim->game));
    game_init(&sim->game, seed);
    fprintf(stderr, "sim: game_init seed=%u\n", (unsigned)seed);
}

/* "APP EXITED — press any key to restart" screen, drawn with shim primitives. */
static void draw_exit_screen(Canvas* canvas) {
    canvas_reset(canvas);
    canvas_set_font(canvas, FontPrimary);
    canvas_draw_str_aligned(canvas, 64, 27, AlignCenter, AlignBottom, "APP EXITED");
    canvas_set_font(canvas, FontSecondary);
    canvas_draw_str_aligned(canvas, 64, 42, AlignCenter, AlignBottom, "press any key");
    canvas_draw_str_aligned(canvas, 64, 53, AlignCenter, AlignBottom, "to restart");
}

static void render(Sim* sim) {
    if(sim->exited) {
        draw_exit_screen(&sim->canvas);
    } else {
        /* Like the GUI's ViewPort draw callback: start from a clean canvas. */
        canvas_reset(&sim->canvas);
        game_draw(&sim->canvas, &sim->game);
    }
}

static bool parse_key_name(const char* name, InputKey* out) {
    if(!name) return false;
    if(strcasecmp(name, "up") == 0) {
        *out = InputKeyUp;
    } else if(strcasecmp(name, "down") == 0) {
        *out = InputKeyDown;
    } else if(strcasecmp(name, "left") == 0) {
        *out = InputKeyLeft;
    } else if(strcasecmp(name, "right") == 0) {
        *out = InputKeyRight;
    } else if(strcasecmp(name, "ok") == 0 || strcasecmp(name, "enter") == 0) {
        *out = InputKeyOk;
    } else if(strcasecmp(name, "back") == 0) {
        *out = InputKeyBack;
    } else {
        return false;
    }
    return true;
}

static void handle_key(Sim* sim, InputKey key, bool pressed) {
    if(sim->exited) {
        /* Any key press restarts the app after an exit request. */
        if(pressed) {
            reset_app(sim, sim->seed + 1u);
        }
        return;
    }

    /* game_on_input() is called for every press AND release, as on device. */
    bool exit_requested = game_on_input(&sim->game, key, pressed);
    if(exit_requested && !sim->exited) {
        sim->exited = true;
        fprintf(stderr, "sim: game_on_input(%s, %s) -> exit\n", input_get_key_name(key), pressed ? "down" : "up");
    } else if(pressed) {
        fprintf(stderr, "sim: key %s down\n", input_get_key_name(key));
    }
}

/* ------------------------------------------------------------------------- */
/* stdin command processing                                                  */

static char g_line[512];
static size_t g_line_len = 0;

/* Returns false when the loop should stop (quit / EOF). */
static bool process_command(Sim* sim, char* line) {
    char* save = NULL;
    char* cmd = strtok_r(line, " \t\r\n", &save);
    if(!cmd) return true;

    if(strcmp(cmd, "key") == 0) {
        char* name = strtok_r(NULL, " \t\r\n", &save);
        char* act = strtok_r(NULL, " \t\r\n", &save);
        InputKey key;
        if(!parse_key_name(name, &key) || !act) {
            fprintf(stderr, "sim: bad key command (use: key <up|down|left|right|ok|back> <down|up>)\n");
            return true;
        }
        bool pressed;
        if(strcasecmp(act, "down") == 0 || strcasecmp(act, "press") == 0) {
            pressed = true;
        } else if(strcasecmp(act, "up") == 0 || strcasecmp(act, "release") == 0) {
            pressed = false;
        } else {
            fprintf(stderr, "sim: bad key action '%s' (use down|up)\n", act);
            return true;
        }
        if(!sim->paused) handle_key(sim, key, pressed);
        return true;
    }
    if(strcmp(cmd, "reset") == 0) {
        reset_app(sim, sim->seed + 1u);
        if(!sim->paused) {
            sim->last_update_ns = now_ns();
            sim->next_frame_ns = sim->last_update_ns;
        }
        return true;
    }
    if(strcmp(cmd, "pause") == 0) {
        if(!sim->paused) fprintf(stderr, "sim: paused\n");
        sim->paused = true;
        return true;
    }
    if(strcmp(cmd, "resume") == 0) {
        if(sim->paused) {
            fprintf(stderr, "sim: resumed\n");
            sim->paused = false;
            sim->last_update_ns = now_ns();
            sim->next_frame_ns = sim->last_update_ns;
        }
        return true;
    }
    if(strcmp(cmd, "quit") == 0 || strcmp(cmd, "exit") == 0) {
        sim->running = false;
        return false;
    }
    fprintf(stderr, "sim: unknown command '%s'\n", cmd);
    return true;
}

/* Read whatever stdin has available right now and process complete lines.
 * Returns false on quit/EOF. */
static bool drain_stdin(Sim* sim) {
    char buf[256];
    for(;;) {
        ssize_t n = read(STDIN_FILENO, buf, sizeof(buf));
        if(n > 0) {
            for(ssize_t i = 0; i < n; i++) {
                char ch = buf[i];
                if(ch == '\n') {
                    g_line[g_line_len] = '\0';
                    g_line_len = 0;
                    if(!process_command(sim, g_line)) return false;
                } else if(g_line_len + 1 < sizeof(g_line)) {
                    g_line[g_line_len++] = ch;
                } else {
                    /* overlong line: drop it */
                    g_line_len = 0;
                    fprintf(stderr, "sim: command line too long, dropped\n");
                }
            }
            continue;
        }
        if(n == 0) {
            if(g_line_len > 0) {
                g_line[g_line_len] = '\0';
                g_line_len = 0;
                if(!process_command(sim, g_line)) return false;
            }
            fprintf(stderr, "sim: stdin closed, exiting\n");
            sim->running = false;
            return false;
        }
        if(errno == EINTR) continue;
        if(errno == EAGAIN || errno == EWOULDBLOCK) return true;
        fprintf(stderr, "sim: stdin read error: %s\n", strerror(errno));
        sim->running = false;
        return false;
    }
}

/* Wait up to timeout_ms for stdin to become readable; returns true if data
 * might be available (or on hangup). */
static bool poll_stdin(int timeout_ms) {
    struct pollfd pfd;
    pfd.fd = STDIN_FILENO;
    pfd.events = POLLIN;
    pfd.revents = 0;
    int r;
    do {
        r = poll(&pfd, 1, timeout_ms);
    } while(r < 0 && errno == EINTR);
    return r > 0;
}

/* ------------------------------------------------------------------------- */
/* Main loop (60 Hz, real-time dt in integer ms)                             */

static int run_interactive(Sim* sim, const char* dump_path) {
    /* Non-blocking stdin: we only read after poll() reports readiness. */
    int flags = fcntl(STDIN_FILENO, F_GETFL, 0);
    if(flags >= 0) fcntl(STDIN_FILENO, F_SETFL, flags | O_NONBLOCK);

    uint64_t now = now_ns();
    sim->last_update_ns = now;
    sim->next_frame_ns = now;
    sim->frame_ns = SIM_FRAME_NS;

    fprintf(stderr, "sim: streaming %ux%u frames at %u Hz (stdin: key/reset/pause/resume/quit)\n",
            CANVAS_HOST_WIDTH, CANVAS_HOST_HEIGHT, SIM_FPS);

    while(sim->running && !g_stop) {
        if(sim->paused) {
            if(poll_stdin(100)) {
                if(!drain_stdin(sim)) break;
            }
            if(!sim->paused) {
                sim->last_update_ns = now_ns();
                sim->next_frame_ns = sim->last_update_ns;
            }
            continue;
        }

        now = now_ns();
        if(now < sim->next_frame_ns) {
            int64_t wait_ms = (int64_t)((sim->next_frame_ns - now + 999999ull) / 1000000ull);
            if(wait_ms > 1000) wait_ms = 1000;
            if(poll_stdin((int)wait_ms)) {
                if(!drain_stdin(sim)) break;
            }
            if(!sim->running) break;
            if(sim->paused) continue;
            now = now_ns();
            if(now < sim->next_frame_ns) continue; /* input handled; frame not due yet */
        }

        /* Frame deadline reached: advance the game by the real elapsed ms. */
        uint32_t dt_ms = (uint32_t)((now - sim->last_update_ns) / 1000000ull);
        if(dt_ms > 0) {
            if(dt_ms > SIM_MAX_DT_MS) dt_ms = SIM_MAX_DT_MS;
            if(!sim->exited) game_update(&sim->game, dt_ms);
            sim->last_update_ns = now;
        }

        render(sim);
        if(!write_frame(sim)) {
            fprintf(stderr, "sim: stdout closed, exiting\n");
            break;
        }

        sim->next_frame_ns += sim->frame_ns;
        if(sim->next_frame_ns <= now) sim->next_frame_ns = now + sim->frame_ns;
    }

    if(sim->have_frame && dump_path) {
        write_pbm(dump_path, sim->last_frame);
    }
    if(sim->have_frame) {
        fprintf(stderr, "sim: stopped after last frame (%u ink pixels, seed %u)\n",
                count_ink_pixels(sim->last_frame), (unsigned)sim->seed);
    }
    return 0;
}

static int run_headless(Sim* sim, unsigned frames, const char* dump_path) {
    if(!sprites_self_check()) {
        fprintf(stderr, "sim: sprite self-check FAILED\n");
        return 1;
    }
    canvas_host_init(&sim->canvas);
    reset_app(sim, sim->seed);

    for(unsigned i = 0; i < frames; i++) {
        game_update(&sim->game, HEADLESS_DT_MS);
        canvas_reset(&sim->canvas);
        game_draw(&sim->canvas, &sim->game);
    }

    const uint8_t* fb = canvas_get_buffer(&sim->canvas);
    unsigned ink = count_ink_pixels(fb);
    fprintf(stderr, "sim: headless ok — %u frames @ %u ms dt, seed %u, %u ink pixels\n",
            frames, HEADLESS_DT_MS, (unsigned)sim->seed, ink);
    if(dump_path && !write_pbm(dump_path, fb)) return 1;
    return 0;
}

/* ------------------------------------------------------------------------- */

static void print_usage(FILE* out) {
    fprintf(out,
            "usage: sim [options]\n"
            "  --seed N         initial seed passed to game_init() (default: time-based)\n"
            "  --headless N     run N frames at fixed %u ms dt, no stdin/stdout frames, exit 0\n"
            "  --dump-pbm FILE  write the last rendered frame as binary PBM (P4, 128x64)\n"
            "  --help           show this help\n"
            "stdin commands: key <up|down|left|right|ok|back> <down|up>, reset, pause, resume, quit\n"
            "stdout: raw %u-byte frames, fb[(y>>3)*128 + x] bit (y&7), 1 = ink\n",
            HEADLESS_DT_MS, FRAME_BYTES);
}

int main(int argc, char** argv) {
    static Sim sim;
    bool have_seed = false;
    uint32_t seed = 0;
    unsigned headless_frames = 0;
    bool headless = false;
    const char* dump_path = NULL;

    for(int i = 1; i < argc; i++) {
        const char* arg = argv[i];
        if(strcmp(arg, "--help") == 0 || strcmp(arg, "-h") == 0) {
            print_usage(stderr);
            return 0;
        } else if(strcmp(arg, "--seed") == 0 && i + 1 < argc) {
            seed = (uint32_t)strtoul(argv[++i], NULL, 0);
            have_seed = true;
        } else if(strcmp(arg, "--headless") == 0 && i + 1 < argc) {
            headless_frames = (unsigned)strtoul(argv[++i], NULL, 0);
            headless = true;
        } else if(strcmp(arg, "--dump-pbm") == 0 && i + 1 < argc) {
            dump_path = argv[++i];
        } else {
            fprintf(stderr, "sim: unknown or incomplete option '%s'\n", arg);
            print_usage(stderr);
            return 2;
        }
    }

    if(isatty(STDERR_FILENO)) setvbuf(stderr, NULL, _IOLBF, 0);
    signal(SIGPIPE, SIG_IGN);
    signal(SIGINT, on_signal);
    signal(SIGTERM, on_signal);

    sim.running = true;
    sim.paused = false;
    sim.seed = have_seed ? seed : (now_seconds() ^ ((uint32_t)getpid() << 16));

    canvas_host_init(&sim.canvas);

    if(headless) {
        return run_headless(&sim, headless_frames, dump_path);
    }
    reset_app(&sim, sim.seed);
    return run_interactive(&sim, dump_path);
}