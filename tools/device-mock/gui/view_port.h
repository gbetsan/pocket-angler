#pragma once
#include <stdint.h>
#include <stdbool.h>
#include <gui/canvas.h>
#include <input/input.h>
typedef void (*ViewPortDrawCallback)(Canvas* canvas, void* context);
typedef void (*ViewPortInputCallback)(InputEvent* event, void* context);
typedef struct ViewPort ViewPort;
struct ViewPort { ViewPortDrawCallback draw_cb; void* draw_ctx; ViewPortInputCallback input_cb; void* input_ctx; bool enabled; void* priv; };
ViewPort* view_port_alloc(void);
void view_port_free(ViewPort* vp);
void view_port_draw_callback_set(ViewPort* vp, ViewPortDrawCallback cb, void* ctx);
void view_port_input_callback_set(ViewPort* vp, ViewPortInputCallback cb, void* ctx);
void view_port_update(ViewPort* vp);
void view_port_enabled_set(ViewPort* vp, bool enabled);
