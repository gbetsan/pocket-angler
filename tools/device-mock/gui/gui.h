#pragma once
#include "view_port.h"
typedef struct Gui Gui;
enum { GuiLayerFullscreen = 0 };
void gui_add_view_port(Gui* gui, ViewPort* vp, int layer);
void gui_remove_view_port(Gui* gui, ViewPort* vp);
