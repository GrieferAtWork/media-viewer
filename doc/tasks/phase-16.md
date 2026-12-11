## Phase 16 — Preloading prev/next

1. After the current item is loaded, kick a background load for prev/next.
2. Preload errors are silent until navigation.
3. During navigation, the previous item is moved to the preload-cache.

**Tests**
- `T16.1 next_preloaded_by_default` — the next image is resident before navigation; navigating to it takes zero decode steps.
- `T16.2 prev_not_preloaded_by_default` — prev slot empty unless configured.
- `T16.3 preload_errors_deferred` — a corrupted preload target shows no error until navigated to.
- `T16.4 categories_excluded` — video/txt/SVG never occupy a preload slot.
- `T16.5 memory_capped` — resident preloads ≤ 2; memory returns to baseline after navigating past them.
- `T16.6 svg_not_prerasterized` — SVGs are preloaded, but not prerasterized.

**Commit.**
