# Pocket Angler host emulator (dev-only; NOT part of the FAP build).
#
#   make sim      build emu/build/sim with the system clang
#   make dev      watcher + rebuild + browser at http://127.0.0.1:5173
#   make smoke    headless smoke test (60 frames, fixed 16 ms dt, PBM dump)
#   make barcheck host check of the play top bar (rows 0..6)
#   make clean    remove emu/build
#
# Overrides (e.g. to test against a mock game kept outside the repo):
#   make sim GAME_SRC=/tmp/emu-mock/game.c GAME_INC=/tmp/emu-mock
# Defaults: every module in ../src (and its game/, render/ subfolders) except
# main.c (the Flipper glue): game/*.c (logic + persistence), render/*.c (drawing).

ifeq ($(origin CC),default)
CC := clang
endif
AR ?= ar

GAME_DIR ?= ../src
GAME_INC ?= $(GAME_DIR)
ifdef GAME_SRC
GAME_SRCS := $(GAME_SRC)
else
GAME_SRCS := $(sort $(filter-out $(GAME_DIR)/main.c,$(wildcard $(GAME_DIR)/*.c $(GAME_DIR)/*/*.c)))
endif
BUILD_DIR ?= build

SIM := $(BUILD_DIR)/sim
BAR_CHECK := $(BUILD_DIR)/bar_check
OBJ_DIR := $(BUILD_DIR)/u8g2
LIBU8G2 := $(BUILD_DIR)/libu8g2.a

INCLUDES := -I$(GAME_INC) -I$(GAME_INC)/game -I$(GAME_INC)/render -Iinclude -Ishim -Ishim/u8g2
CFLAGS ?= -std=c11 -O2 -g -Wall -Wextra $(INCLUDES)
U8G2_CFLAGS := $(CFLAGS) -w
LDFLAGS ?=

# Vendored u8g2 core (BSD-2-Clause, from flipperzero-firmware/lib/u8g2) is built
# once into a static library so only the game and the sim are recompiled on save.
U8G2_SRCS := $(sort $(wildcard shim/u8g2/*.c))
U8G2_OBJS := $(patsubst shim/u8g2/%.c,$(OBJ_DIR)/%.o,$(U8G2_SRCS))

# Our sources: compiled strict (-Wall -Wextra) on every rebuild.
SIM_SRCS := sim_main.c $(sort $(wildcard shim/*.c))
SIM_HDRS := include/gui/canvas.h include/input/input.h shim/canvas_host.h \
            $(wildcard shim/u8g2/*.h) $(sort $(wildcard shim/*.h)) \
            $(sort $(wildcard $(GAME_INC)/*.h $(GAME_INC)/*/*.h))

# Tracks which GAME_SRC / GAME_INC the current build used, so switching between
# the real game and a mock (or editing any game header) always forces a relink.
CONFIG_STAMP := $(BUILD_DIR)/config.stamp
CONFIG_LINE := GAME_SRCS=$(GAME_SRCS) GAME_INC=$(GAME_INC)

.PHONY: all sim dev smoke barcheck clean FORCE

all: sim

sim: $(SIM)

$(BUILD_DIR) $(OBJ_DIR):
	@mkdir -p $@

$(CONFIG_STAMP): FORCE | $(BUILD_DIR)
	@printf '%s\n' '$(CONFIG_LINE)' | cmp -s - $@ || printf '%s\n' '$(CONFIG_LINE)' > $@

FORCE:

$(OBJ_DIR)/%.o: shim/u8g2/%.c | $(BUILD_DIR) $(OBJ_DIR)
	$(CC) $(U8G2_CFLAGS) -c $< -o $@

$(LIBU8G2): $(U8G2_OBJS)
	@rm -f $@
	$(AR) rcs $@ $(U8G2_OBJS)

$(SIM): $(GAME_SRCS) $(SIM_SRCS) $(SIM_HDRS) $(LIBU8G2) $(CONFIG_STAMP) | $(BUILD_DIR)
	$(CC) $(CFLAGS) -o $@ $(GAME_SRCS) $(SIM_SRCS) $(LIBU8G2) $(LDFLAGS)

dev: $(SIM)
	GAME_SRC=$(if $(GAME_SRC),$(abspath $(GAME_SRC))) GAME_DIR=$(abspath $(GAME_DIR)) GAME_INC=$(abspath $(GAME_INC)) exec node dev.mjs

smoke: $(SIM)
	@rm -f $(BUILD_DIR)/smoke.pbm
	@$(SIM) --headless 60 --seed 1 --dump-pbm $(BUILD_DIR)/smoke.pbm
	@test -s $(BUILD_DIR)/smoke.pbm || { echo "smoke FAILED: no PBM written"; exit 1; }
	@echo "smoke OK: 60 headless frames rendered; $(BUILD_DIR)/smoke.pbm $$(wc -c < $(BUILD_DIR)/smoke.pbm) bytes"

$(BAR_CHECK): bar_check.c $(GAME_SRCS) $(SIM_HDRS) $(LIBU8G2) $(CONFIG_STAMP) | $(BUILD_DIR)
	$(CC) $(CFLAGS) -o $@ $(GAME_SRCS) bar_check.c shim/canvas.c shim/input.c $(LIBU8G2) $(LDFLAGS)

barcheck: $(BAR_CHECK)
	@$(BAR_CHECK)

clean:
	rm -rf $(BUILD_DIR)