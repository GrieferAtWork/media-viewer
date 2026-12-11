## Phase 7 — Control bar, keyboard, mouse, right-click menu

**Goal:** the actual GDI UI, fully driveable by the harness.

1. `ui_bar.c`: real `BUTTON`/`Trackbar` controls with stable IDs (`prev`, `next`, `fullscreen`, `playpause`, `seek`, `zoomfit`, `zoomin`, `zoomout`, `volume`; some always invisible until Phase 8 / 13 resp.); visibility rules per config; hidden in fullscreen.
2. `input.c`: keyboard dispatch through the configurable binding map; mouse wheel/drag/double-click/single-click.
3. `ui_menu.c`: right-click menu whose items mirror the keyboard commands + "Open in default program".

**Tests**
- `T7.1 prev_next_state` — with a seeded view-order (internal `vo_seed()` API), buttons are enabled/disabled per neighbour availability and per loop config; disabled buttons are no-ops even when clicked.
- `T7.2 fullscreen_button` ≡ `T7.3 F11` ≡ `T7.4 double_click` — all three produce the identical state change.
- `T7.5 ESC_exits_fullscreen` — and does nothing when not fullscreen.
- `T7.6 zoom_cycle` — `O` cycles Fit→Fill→100%→Fit.
- `T7.7 WASD_pan` — each key moves the pan vector in the expected direction.
- `T7.8 bar_visibility_modes` — `never` / `animation-only` / `always` verified by pixel probes on the bar band.
- `T7.9 wheel_zoom_direction` and `T7.10 drag_pan` — injected mouse events change zoom/pan as expected.
- `T7.11 menu_items` — menu text contains the same actions as the keyboard map (compare the two lists programmatically).
- `T7.12 bindings_config_live` — reconfiguring a binding mid-run immediately changes what the key does (no restart).
- `T7.13 zoom_not_shown_for_text` — zoom controls are hidden for pure `.txt` media.

**Commit.**
