# Pocket Angler - working rules

## Branches & commits (agents included)
- Do NOT commit directly to `main` unless the user explicitly asks for it.
- Every agent task works on its own branch named `agent/<topic>` (in a
  worktree when available), created from the current `main`.
- Commit in small, focused commits on that branch; report the branch name and
  a short summary of what changed and how it was verified.
- End commit messages with `Co-Authored-By: Claude Code <noreply@anthropic.com>`.
- The integrator merges `agent/*` branches into `main` after review.

## Build & verify before finishing
- `make -s -C emu sim` and `make -s -C emu smoke` must pass (host emulator,
  strict `-Wall -Wextra`).
- `make build` (ufbt) must still produce `dist/pocket_angler.fap`.
- Pure game/render modules (`src/game*.c`, `src/render*.c`, `src/save.c`) depend
  only on the SDK's `<gui/canvas.h>` / `<input/input.h>` - never on furi/storage.
- `src/main.c` is the only file that includes furi headers.
- Stay inside the files needed for the task; don't rework unrelated screens.
- Keep the 128x64 1-bit layout: no bottom hint bar and no on-screen
  button-instruction text (`OK:...`, `BACK:...`, `KEY:VERB`) - controls are
  self-explanatory; status line rows 0..6, waterline rows 18.., water column to
  row 57, seabed 58..63, HUD panel 52..63.
