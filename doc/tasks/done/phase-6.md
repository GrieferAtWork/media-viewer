## Phase 6 — Zoom, pan and sampling math

**Goal:** the transform model and the four resampling modes, before they are wired to the mouse.

1. `transform.c`: zoom modes Fit/Fill/100%; anchor point; pan offset; clamping; "allow pan beyond edges".
2. `scale.c`: nearest + linear (upscale), nearest + area-average (downscale). Pure functions: `scale_nearest(src,dst)`, `scale_linear(...)`, `scale_area(...)`.

**Tests**
- `T6.1 fit_vs_fill` — 100×50 media in 200×200 window: Fit ⇒ 2×, Fill ⇒ 4×. Exact.
- `T6.2 zoom_100` — displayed size equals native size.
- `T6.3 plus_minus_step` — with `zoom_step=0.15`, two presses of `+` produce exactly 1.15² relative zoom; step change via config is honoured.
- `T6.4 wheel_anchor` — zoom around the cursor point `(x,y)`: the media pixel under `(x,y)` is still under `(x,y)` after the zoom (computed analytically and verified by pixel probes).
- `T6.5 resize_fit` — changing window size while Fit/Fill recomputes zoom so fit/fill still holds.
- `T6.6 resize_100pct` — changing window size at 100% keeps the on-screen centre of the media identical.
- `T6.7 pan_clamp_off` — with clamping on, pan cannot push the image fully out of view; with clamping off, beyond-edge pixels are display background.
- `T6.8 upscale_nearest` / `T6.9 upscale_linear` / `T6.10 downsample_area` — tiny seeded fixtures with hand-computed expected outputs (exact integer/float comparisons).
- `T6.11 scaling_mode_configs` — image/animation/video-upscale / -downscale each select the right kernel (dispatch assertion).
- `T6.12 checkerboard_invariant` — checkerboard tile boundaries are at the same screen positions at zoom 1.0 and zoom 4.0; the checkerboard is only drawn inside the media rect, outside it is display background.
- `T6.13 fit_bars_visible` — even with pan-beyond-edges disabled, Fit zoom still shows display-background bars.

**Commit.**
