/**
 * @file input.h
 * Host-side shim of the Flipper Zero SDK <input/input.h> (development subset).
 *
 * Mirrors the real SDK's names, enum order and values so the pure game module
 * compiles unchanged on the host. The real <input/input.h> pulls in
 * <furi_hal_resources.h>; this shim is self-contained.
 *
 * Reference: flipperzero-firmware/applications/services/input/input.h and
 * targets/f7/furi_hal/furi_hal_resources.h (InputKey)
 */

#pragma once

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/** Input key identifiers. Order and values match the firmware. */
typedef enum {
    InputKeyUp,
    InputKeyDown,
    InputKeyRight, /**< Notice: Right precedes Left in the SDK enum. */
    InputKeyLeft,
    InputKeyOk,
    InputKeyBack,
    InputKeyMAX, /**< Special value */
} InputKey;

/** Input Types. Some are physical events, some logical. */
typedef enum {
    InputTypePress, /**< Press event, emitted after debounce */
    InputTypeRelease, /**< Release event, emitted after debounce */
    InputTypeShort, /**< Short event, emitted after release within long-press interval */
    InputTypeLong, /**< Long event, emitted after long-press threshold */
    InputTypeRepeat, /**< Repeat event, emitted while held */
    InputTypeMAX, /**< Special value for exceptional */
} InputType;

#define RECORD_INPUT_EVENTS            "input_events"
#define INPUT_SEQUENCE_SOURCE_HARDWARE (0u)
#define INPUT_SEQUENCE_SOURCE_SOFTWARE (1u)

/** Input Event, as dispatched by the GUI ViewPort on device. */
typedef struct {
    union {
        uint32_t sequence;
        struct {
            uint8_t sequence_source : 2;
            uint32_t sequence_counter : 30;
        };
    };
    InputKey key;
    InputType type;
} InputEvent;

const char* input_get_key_name(InputKey key);
const char* input_get_type_name(InputType type);

#ifdef __cplusplus
}
#endif