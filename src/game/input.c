// Pocket Angler - per-screen input state machine: dock, pause overlay, title /
// mode-select keys, and the play keys (cast pull, strike, reel, give line).

#include "game_internal.h"

// ---------------------------------------------------------------------------
// Tunables
// ---------------------------------------------------------------------------

#define STRIKE_LOCKOUT_MS 120
#define RESULT_MIN_AGE_MS 350
#define SUMMARY_MIN_AGE_MS 400
#define SPOOK_QUIET_MS 2500

// ---------------------------------------------------------------------------
// Wait input
// ---------------------------------------------------------------------------

static void wait_on_ok(GameState* state) {
    if(state->biting) {
        if(state->bite_age_ms >= STRIKE_LOCKOUT_MS) {
            hook_fish(state);
        }
        return;
    }
    if(state->nibble_window_ms > 0) {
        // Struck too early: the fish is spooked and bolts, the spot goes
        // quiet, and the bait charge is deducted (persisted at the next save).
        if(state->save.bait_charges > 0) {
            state->save.bait_charges--;
        }
        if(fish_spook_focus(state)) state->quiet_ms = SPOOK_QUIET_MS;
        fish_cancel_focus(state);
        return;
    }
    // Early reel-in: the lure heads back to the rod. The cast was already
    // spent when it left the rod, and the lure has to come all the way in
    // before the next cast can start.
    queue_sfx(state, GameSfxUi);
    enter_retrieve(state);
}

// ---------------------------------------------------------------------------
// Input
// ---------------------------------------------------------------------------

static void dock_on_key(GameState* state, InputKey key) {
    switch(key) {
    case InputKeyLeft:
        state->dock_tab = (uint8_t)((state->dock_tab + DockTabCount - 1) % DockTabCount);
        break;
    case InputKeyRight:
        state->dock_tab = (uint8_t)((state->dock_tab + 1) % DockTabCount);
        break;
    case InputKeyUp:
        if(state->dock_tab == DockTabShop && state->shop_cursor > 0) {
            state->shop_cursor--;
        } else if(state->dock_tab == DockTabLog && state->log_cursor > 0) {
            state->log_cursor--;
        }
        break;
    case InputKeyDown:
        if(state->dock_tab == DockTabShop && state->shop_cursor + 1 < ShopItemCount) {
            state->shop_cursor++;
        } else if(state->dock_tab == DockTabLog && (int32_t)state->log_cursor + 1 < (int32_t)SPECIES_COUNT) {
            state->log_cursor++;
        }
        break;
    case InputKeyOk:
        if(state->dock_tab == DockTabCast) {
            start_trip(state);
        } else if(state->dock_tab == DockTabShop) {
            shop_buy(state);
        }
        break;
    case InputKeyBack:
        state->screen = ScreenModeSelect;
        break;
    default:
        break;
    }
}

static void pause_on_key(GameState* state, InputKey key) {
    switch(key) {
    case InputKeyUp:
        state->pause_cursor = (uint8_t)((state->pause_cursor + PauseCount - 1) % PauseCount);
        break;
    case InputKeyDown:
        state->pause_cursor = (uint8_t)((state->pause_cursor + 1) % PauseCount);
        break;
    case InputKeyOk:
        if(state->pause_cursor == PauseResume) {
            state->paused = false;
        } else if(state->pause_cursor == PauseSound) {
            state->save.sound_on = state->save.sound_on ? 0 : 1;
            state->save_dirty = true;
            if(state->save.sound_on) queue_sfx(state, GameSfxUi);
        } else if(state->pause_cursor == PauseQuit) {
            state->paused = false;
            state->holding = false;
            state->pay_line = false;
            state->cast_charging = false;
            state->power_milli = 0;
            fish_calm_down(state);
            state->dock_tab = DockTabCast;
            state->screen = ScreenDock;
        }
        break;
    case InputKeyBack:
        state->paused = false;
        break;
    default:
        break;
    }
}

static void play_on_key(GameState* state, InputKey key, bool pressed) {
    switch(state->screen) {
    case ScreenCast:
        if(key == InputKeyOk) {
            if(pressed) {
                // Start (or restart) the pull-back; a repeated press mid-pull
                // does not reset the charge.
                if(!state->cast_charging) {
                    state->cast_charging = true;
                    state->power_milli = 0;
                }
            } else if(state->cast_charging) {
                // Release casts with whatever power has been loaded.
                state->cast_charging = false;
                cast_lock(state);
            }
        }
        break;
    case ScreenWait:
        if(key == InputKeyOk && pressed) {
            wait_on_ok(state);
        } else if(key == InputKeyDown) {
            state->pay_line = pressed; // release the line: lure sinks deeper
        }
        break;
    case ScreenFight:
        if(key == InputKeyOk) {
            state->holding = pressed;
        } else if(key == InputKeyDown) {
            state->pay_line = pressed; // release the line: give the fish line
        }
        break;
    case ScreenRetrieve:
        if(key == InputKeyOk) {
            state->holding = pressed; // reel the lure back to the rod
        } else if(key == InputKeyDown) {
            state->pay_line = pressed; // release the line back into the water
        }
        break;
    default:
        break;
    }
}

bool game_on_input(GameState* state, InputKey key, bool pressed) {
    switch(state->screen) {
    case ScreenTitle:
        if(!pressed) return false;
        if(key == InputKeyBack) return true;
        if(key == InputKeyOk) {
            state->screen = ScreenModeSelect;
            queue_sfx(state, GameSfxUi);
        }
        return false;

    case ScreenModeSelect:
        if(pressed) {
            if(key == InputKeyBack) {
                state->screen = ScreenTitle;
            } else if(key == InputKeyLeft) {
                uint8_t modes = game_mode_count();
                state->mode_index = (uint8_t)((state->mode_index + modes - 1) % modes);
            } else if(key == InputKeyRight) {
                state->mode_index = (uint8_t)((state->mode_index + 1) % game_mode_count());
            } else if(key == InputKeyOk) {
                if(MODES[state->mode_index].available) {
                    state->screen = ScreenDock;
                    state->dock_tab = DockTabCast;
                    queue_sfx(state, GameSfxUi);
                } else {
                    queue_sfx(state, GameSfxDenied);
                }
            }
        }
        return false;

    case ScreenDock:
        if(pressed) dock_on_key(state, key);
        return false;

    case ScreenCast:
    case ScreenWait:
    case ScreenFight:
    case ScreenRetrieve:
        if(state->paused) {
            if(pressed) pause_on_key(state, key);
            return false;
        }
        if(pressed && key == InputKeyBack) {
            state->paused = true;
            state->pause_cursor = PauseResume;
            state->holding = false;
            state->pay_line = false;
            // Pausing cancels any cast pull: resuming returns to the cast
            // screen with the rod forward and the charge reset.
            state->cast_charging = false;
            state->power_milli = 0;
            return false;
        }
        play_on_key(state, key, pressed);
        return false;

    case ScreenResult:
        if(pressed && key == InputKeyOk && state->result_age_ms >= RESULT_MIN_AGE_MS) {
            result_continue(state);
        }
        return false;

    case ScreenSummary:
        if(pressed && key == InputKeyOk && state->summary_age_ms >= SUMMARY_MIN_AGE_MS) {
            start_trip(state);
        } else if(pressed && key == InputKeyBack) {
            state->dock_tab = DockTabCast;
            state->screen = ScreenDock;
        }
        return false;
    }
    return false;
}
