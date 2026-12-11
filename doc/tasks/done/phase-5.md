## Phase 5 — Asynchronous loading, thumbnails, "Loading…" overlay, cancellation

**Goal:** main thread never blocks; a loader thread does the work and can be aborted mid-flight.

1. Loader thread + request queue; `media_load_request(item)` returns immediately.
2. Thumbnail stage: JPEG EXIF thumbnail, PSD thumbnail plane, video poster (Phase 13). If present, thumbnail is promoted to "displayable media" instantly, full image replaces it when ready.
3. Overlay: only if the full decode takes longer than 10 ms of *decode* time (passive timer started when request is issued; no polling).
4. Cancellation: a navigation request kills the primary in-flight decode (cooperative flag checked in chunk loops); the new item is loaded instead.
5. If no thumbnail exists, the previous media stays on screen.
6. Extensible to allow media preloading in phase 16

**Tests**
- `T5.1 thumbnail_first` — a fixture with an embedded thumbnail: immediately after request, the visible pixels match the *thumbnail* (smaller geometry), and later match the full image.
- `T5.2 loading_overlay` — decode of a deliberately large fixture (4000×4000 PNG) → overlay text is present in the capture at the moment the loader is still working (wait on loader state, not sleep).
- `T5.3 no_overlay_for_fast` — small fixture finishes before any overlay is drawn.
- `T5.4 previous_stays` — start loading an unknown-format file; assert capture still equals the previously displayed media.
- `T5.5 cancel_on_navigate` — request a huge file, then immediately `ui_send_key(VK_RIGHT)`; assert the loader reports `cancelled` for the first and `loaded` for the second, and the second is what is on screen.
- `T5.6 zoom_survives_promotion` — pan/zoom applied while the thumbnail is showing is preserved exactly when the full image replaces it.
- `T5.7 main_thread_never_blocks` — the UI thread's render function is callable while a load is in progress (assert it returns within a bounded number of internal steps, not by timing).
- `T5.8 loader_is_reentrant` — 50 rapid navigation requests in a row end with exactly one loaded item and no leaked buffers (assert live allocation counter returns to baseline).

**Commit.**
