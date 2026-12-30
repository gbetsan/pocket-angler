# Pocket Angler - top-level developer shortcuts.
#
#   make build      build the .fap for Flipper Zero (ufbt)
#   make launch     build and upload/run on a connected Flipper (ufbt launch)
#   make dev        browser hot-reload emulator (emu/dev.mjs)
#   make smoke      headless emulator smoke test
#   make sprites    regenerate src/render/sprites.{h,c} + shop_sprites.h
#   make clean      remove build outputs
#
# ufbt is looked up in .venv first (see README "Toolchain"), then on PATH.

UFBT ?= $(shell if [ -x .venv/bin/ufbt ]; then echo .venv/bin/ufbt; else echo ufbt; fi)

.PHONY: build launch dev smoke sprites clean

build:
	$(UFBT)

launch:
	$(UFBT) launch

dev:
	$(MAKE) -C emu dev

smoke:
	$(MAKE) -C emu smoke

sprites:
	python3 tools/gen_sprites.py
	python3 tools/gen_shop_sprites.py

clean:
	rm -rf build dist .ufbt .vscode
	$(MAKE) -C emu clean