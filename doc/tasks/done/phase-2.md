## Phase 2 — Window shell + flicker-free rendering pipeline

**Goal:** a real DPI-aware GDI window whose client area I can assert on.

1. `window.c`: create window, DPI awareness (`SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2)`), responsive client sizing, fullscreen mode.
2. `render.c`: off-screen DIB the size of the client area; draw background into it; single `BitBlt` to window. `ui_invalidate()` is the only redraw entry point.
3. Display-background colour taken from config; verify with pixel probes.

**Tests**
- `T2.1 client_size` — after `window_set_size(640,480)`, capture is 640×480 px.
- `T2.2 background_colour` — every pixel in the "no media" area equals the configured display background.
- `T2.3 no_flicker` — full redraw then capture equals capture before redraw for an unchanged scene (proves the buffer is composited atomically, and there is no intermediate visible state).
- `T2.4 fullscreen_hides_bar` — toggling fullscreen (programmatically) removes the bar region; the bar rows become display background.
- `T2.5 dpi_scaling` — bar/control heights scale by `GetDpiForWindow/96`; a control window's `GetWindowRect` height is the DPI-scaled value.
- `T2.6 resize_reactivity` — resize triggers exactly one render pass and the new capture contains the bar in the new geometry.
- `T2.7 degenerate_sizes` — resize to minimal window size and 3000×3000 without crash or allocation failure (dynamic buffers, no fixed limits).

**Commit.**
