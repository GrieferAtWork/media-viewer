## Phase 16 — Preloading prev/next

**Goal:** one step left or right shows a neighbour that is already decoded: the
pipeline keeps `Media` objects for the view-order entries around the cursor and
rotates them on navigation instead of building them when the cursor arrives.

### What already exists (earlier phases)

- `preload-prev` / `preload-next` (`CFG_BOOL`, `false` / `true`) in
  `src/app/config.h` and `src/app/config_keys.c`, the settings dialog's
  `View order` → `Preloading` group, and the `doc/config.md` row. Nothing reads
  them: this phase replaces them with the counts below.
- `MediaSplit` already keeps the media objects of the unit it replaced
  (`_prev_a` / `_prev_b`) as backdrops, and `loader_abandon()` already stops a
  decode that is no longer wanted (`doc/split.md`, "Backdrops").
- Loader workers are claimed from the parked pool on demand, so any number of
  live loader threads is possible without touching `LOADER_WORKER_POOL`
  (`doc/loaderthread.md`).

### The cache

It lives in `MediaSplit`: `render.c` navigates, `split.c` owns the objects, so
the rotation belongs to the pipeline.

```c
typedef struct CachedItem {
    char*  _path;      /* [0..1] [owned] the view-order entry, NULL in an empty slot */
    Media* _media;     /* [0..1] [owned] the object decoding it; NULL in an empty slot */
} CachedItem;

typedef struct PreloadCache {
    CachedItem* _slots;   /* [1..1] [owned] [0.._count] nearest neighbour first */
    int         _count;   /* filled slots: never more than the matching config count */
} PreloadCache;
```

`MediaSplit` gains `_cache_prev` and `_cache_next`: a heap array of length
`preload-prev-count` and `preload-next-count` (no allocation at all when the
count is 0). `_prev_a` / `_prev_b` keep their current meaning and ownership only
while the prev cache is off. In any case, the previous media continues to be
displayed after navigation if the new current media is still loading and has not
produced any frames yet.

| rule | behaviour |
|---|---|
| window | slot `i` of `_cache_next` is the entry `vo_index(order) + 1 + i`; slot `i` of `_cache_prev` is the entry `vo_index(order) - 1 - i`. The window is recomputed from the cursor index, so a rename, a delete, a jump from a seed file or a `--vo-seed` list all just slide it |
| units are not cached | the cache holds raw view-order entries. Split pairs are ignored: a unit's side B is still built at navigation time |
| eligibility | any entry a `Media` can be opened for — the kind does not matter. A cached text item holds its decoded document but opens no Scintilla pane until it is displayed; a cached video opens its decoder but takes no frames and no audio until it is displayed; a cached vector keeps only the parsed geometry, rasterised per paint |
| a cached item paints nothing | it is not a pipeline side, so no composite, no "Loading..." overlay, no refine cell cache, no position-store write |
| a cached item tells the UI nothing | a loader nudges the window (`WM_APP`, `LOADER_NUDGE_STAGE` / `LOADER_NUDGE_OVERLAY`) only while it is the item meant to be shown right now. A cached loader posts no message, arms no overlay and its harvested stages are not a change, so a preload causes no repaint, no composite and no commit |
| a cached item still decodes | its stages stay in the loader's queue and `split_poll()` takes them silently, so no published buffer is left queued and no pixel buffer is lost |
| a cached item does not play | the pump is woken only for paced media (`render_paced_media()`), so a cached animation or video decodes no frame and touches no audio while the cursor is elsewhere |
| thread cap | a slot is started only when fewer than `preload-threads` cached loader threads are claimed, nearest slot first; a slot that has not started stays empty until one frees |
| a claim outlives the decode | the cap counts workers a cached loader still holds, not decodes still running. A still image hands its worker back when the decode ends. A cached video keeps one for as long as it is cached - the loader is its decoder and its pump. A cached animation keeps one while its frames are still being read: with `stream-animations` off the handler closes once every frame is decoded and the worker is released, with it on the handler stays open. A slot holding one of those occupies a place in the cap permanently, so the cap can be met for good and no new automatic preload starts until a slot is retired or the cursor moves |
| who starts the next job | the loader whose decode ended starts it: handing its worker back to the pool posts `LOADER_NUDGE_PRELOAD`, and the UI thread answers that nudge with `cache_sync()`, which fills the nearest empty slot from the entries inside the window. No preload manager, no timer, no polling |
| no background threads (`preload-threads` 0) | no cached decode is ever started by the sync. The cache is filled only by navigation: the item the cursor leaves goes into the prev cache (whenever that direction's count is above 0), and the item the cursor lands on is created at that moment if no slot holds it. Stepping back to a cached item is instant; stepping forward always starts a fresh decode |
| retirement | a slot whose entry leaves the window, is deleted (`vo_mark_deleted`), or whose file changes (`WATCH_CHANGED`) is destroyed; the next sync rebuilds it |
| adoption | when the cursor lands on a cached entry, that `Media` becomes the pipeline's side A instead of a new one; the object it replaces has `media_remember_position()` called first, the incoming object is marked displayed, takes its zoom, pan and zoom rule through `media_inherit_view()`, and the stages it already published land on screen with that navigation's own repaint |
| backdrops | with `preload-prev-count` above 0 the object the cursor left is in `_cache_prev` slot 0: it stops painting the pane as soon as the current side has something to show, but it is not freed |
| memory | at most one shown item plus `prev + next` cached ones. A cached item holds what its decode reached - pixels, a text document, an open decoder, parsed vector geometry - never a pane, a frame ring or a raster |

### Steps

1. `src/app/config.h`: `bool preload_prev; bool preload_next;` become
   `int preload_prev_count; int preload_next_count; int preload_thread_limit;`.
2. `src/app/config_keys.c`: drop the two `CFG_BOOL` rows, add
   `{"preload-prev-count",  "Cached items behind the cursor", CFG_INT, "0", OFF(preload_prev_count),  0, 64, true,  true, {NULL}, 0, 0, "list", "View order", "Preloading"}`,
   `{"preload-next-count",  "Cached items ahead of the cursor", CFG_INT, "1", OFF(preload_next_count), 0, 64, true,  true, {NULL}, 0, 0, "list", "View order", "Preloading"}`,
   `{"preload-threads",     "Parallel preload decodes",       CFG_INT, "2", OFF(preload_thread_limit), 0, 16, true,  true, {NULL}, 0, 0, "list", "View order", "Preloading"}`.
3. `src/app/loaderthread.h` / `src/app/loaderthread.c`: a `bool _displayed`
   field, true at init (every pipeline side starts shown), and
   `void loader_set_displayed(LoaderThread* loader, bool shown);   // [lock]`
   plus `bool loader_displayed(LoaderThread* loader);              // [lock]`.
   `publish_stage()` posts the nudge only while `_displayed`; the 10 ms overlay
   arming and `LOADER_NUDGE_FRAME` are gated the same way. The stage is still
   queued either way and `_state_event` still moves, so `loader_wait_idle()` and
   the test waits work on a cached decode. A loader that ends a cached decode posts the new `LOADER_NUDGE_PRELOAD` reason as it hands its worker back to the pool; the UI thread answers it with `cache_sync()` and starts the next slot. No manager, no timer, no polling.
4. `src/app/media.h` / `src/app/media.c`: `void media_set_displayed(Media* media, bool shown);  // [lock]`
   forwarding to the item's loader; `media_overlay_wanted()` is false for an item
   that is not displayed. A stage taken from a non-displayed item is applied to the
   item (pixels, `TextDoc`, geometry) but the parts that only a shown item needs are
   not created: `textview_init()` runs on the first composite of a displayed text
   item, and a video's decode-ahead and audio sink start when its loader becomes
   displayed.
5. `src/app/split.h` / `src/app/split.c`: `CachedItem`, `PreloadCache`, the two
   cache fields, and `static void cache_sync(MediaSplit* s)` — read the three
   config values under `config_lock()`, rebuild both windows from
   `vo_index(s->_order)`, destroy objects that left a window, create objects for
   entries newly inside one subject to the in-flight cap, and call
   `media_set_displayed(m, false)` on every object it creates; with `preload-threads` 0 nothing is preloaded in the background, so only navigation fills a slot. Called from
   `sync_unit()`/`split_show()` and from `split_poll()`; it never blocks, since
   `media_create()` starts the decode on a worker and returns.
6. `src/app/split.c` `set_pair()`: before creating a side A `Media`, look for the
   entry in the prev or next cache; an object found there is moved out of its
   slot, marked displayed, adopted as the side, and given the view of the side it
   replaces through `media_inherit_view()`. A side A object a navigation retires goes into `_cache_prev` slot 0 whenever `preload-prev-count` is above 0 - with `preload-threads` 0 that is the only way a slot is ever filled.
7. `src/app/split.c` `adopt_panes()`: a backdrop owned by a cache slot is dropped
   as a painter but not freed.
8. `src/app/split.c` `split_clear()` / `split_fini()`: release both caches and
   their arrays.
9. `src/app/split.c` `split_poll()` / `test_split_wait_idle()`: harvest the cached
   objects' stages without counting them as a change, and `split_harvest_frames()`
   skips them (they are not paced).
10. `src/app/window.c` `react_to_change()`: a change to a path held by a cache
    slot drops that slot; the next sync rebuilds it.
11. Self-test seam in `src/app/split.h`:
    `Media* test_split_cached_side(const MediaSplit* split, int delta)` (NULL for
    an uncached or empty slot),
    `int test_split_cached_count(const MediaSplit* split, int* prev, int* next)`,
    `int test_split_cached_running(const MediaSplit* split)`,
    `bool test_split_wait_cached(const MediaSplit* split, int timeout_ms)` —
    every cached decode terminal; in `src/app/media.h`:
    `size_t test_media_text_length(Media* media)` — the UTF-8 bytes a text item's
    stage handed it.
12. `src/app/tests/test_core.c` `test_reset_state()`: alongside the
    `video-hardware-decode` pin, set `preload-prev-count` 0 and `preload-next-count`
    0 for every test run — preloading is off unless a test turns it on, so no
    existing test sees extra buffers, loader threads or repaints. `preload-threads`
    needs no pin: `config_reset()` already gives it its default of 2.
    `test_phase1_config.c`'s `.ini` round-trip table keeps the three keys with their
    product defaults (`0` / `1` / `2`): it proves the file reads back, not the
    runtime state. Record the override in `doc/selftest.md` and `doc/harness.md`.
13. Docs: `doc/split.md` (the cache table, the state block, the backdrop rule),
    `doc/config.md` (three rows, defaults `0` / `1` / `2`),
    `doc/loaderthread.md` (the displayed flag, the preload cap, the worker pool),
    `doc/media.md` (displayed vs. cached items), `doc/selftest.md`, `doc/index.md`.

**Tests** — `src/app/tests/test_phase16_preload.c`, table
`phase16_preload_tests[]` registered in `tests/test_core.c`. Each test builds its
own order and scene, sets the counts it needs with `test_config_set_int()` (new in
`src/app/config.h` / `config.c`, beside `test_config_set_bool`), and asserts only
about its own run. `cache_order(n)` seeds n still fixtures; `counts(p, q, r)` is
`preload-prev-count` / `preload-next-count` / `preload-threads`. Fixtures stay
small: nothing here runs near the 1 s budget.

- `T16.1 next_slot_is_filled_and_decoded` — counts 1/0/2, three stills: slot `+1`
  names the second file, its loader is `LOADER_LOADED`, `loader_displayed()` is
  false, and `test_image_live_buffers()` is baseline + 2.
- `T16.2 prev_slot_empty_by_default` — counts 0/1/2, three stills: no slot behind
  the cursor, and stepping back builds a fresh `Media` (one buffer more).
- `T16.3 prev_slot_filled_when_asked` — counts 1/1/2, three stills: the prev slot
  names the entry before the cursor and three buffers are resident.
- `T16.4 deeper_cache_fills_every_slot` — counts 0/3/3, four stills: slots `+1`,
  `+2`, `+3` hold files 2, 3 and 4, four buffers are resident, and each slot's path
  is the entry `render_step()` would land on.
- `T16.5 navigation_adopts_the_cached_object` — counts 1/1/2, four stills: after
  Next, `split_shown_a()` is the object that sat at `+1`, the buffer count is
  unchanged, the left-behind file now sits in the prev slot, and the forward slots
  hold the entries beyond it.
- `T16.6 window_slides_under_counts_2_2` — counts 2/2/2, ten stills: after each of
  five steps exactly two slots sit behind and two ahead, and the entry that left the
  window is no longer cached.
- `T16.7 step_back_reuses_the_object` — counts 1/1/2, three stills: Next then Prev
  shows the first file through the object the prev cache held, no decode starts for
  it, and `test_split_has_no_backdrop()` is true while that cache still owns it.
- `T16.8 view_survives_rotation` — counts 1/1/2, three stills: 200% zoom, a pan and
  the zoom rule all carry across a Next/Prev round trip.
- `T16.9 cap_one_runs_one_nearest_first` — counts 0/4/1, four small fixtures:
  `test_split_cached_running()` never exceeds 1 and the nearest empty slot is the
  one that starts.
- `T16.10 cap_two_runs_two` — counts 0/4/2, four small fixtures: two cached decodes
  are in flight at once.
- `T16.11 a_video_claim_meets_the_cap` — counts 0/2/1, forward pair video then
  still: the video's loader keeps its worker and the still is never started.
- `T16.12 an_animation_claim_ends_and_the_next_starts` — counts 0/2/1, forward pair
  animation then still, `stream-animations` off: the worker is back in the pool once
  every frame is decoded, and the still starts from the finished decode's
  `LOADER_NUDGE_PRELOAD`.
- `T16.13 cap_zero_caches_only_through_navigation` — counts 1/2/0, four stills:
  nothing is cached before the first step and nothing is running; after Next the
  left-behind item is the prev slot, the shown item is in no slot, and stepping back
  reuses it with no decode.
- `T16.14 cap_zero_without_prev_count_frees_it` — counts 0/2/0, three stills: the
  leaving object is freed, one buffer less.
- `T16.15 text_neighbour_cached_without_pane` — counts 1/1/2, image + `.txt`: the
  cached item reports `media_item_present()` and `test_media_text_length()` equals
  the fixture's byte count, while `test_textview_instance_count()` stays 1.
- `T16.16 text_neighbour_shows_its_document_when_shown` — same order, stepped onto:
  the pane opens holding that document.
- `T16.17 video_neighbour_cached_silently` — counts 1/1/2, image + `.mp4`: its
  loader reaches `LOADER_LOADED` with the decoder open, no pixel buffer is produced
  and the audio stub records nothing.
- `T16.18 video_shown_without_a_wait` — same order, stepped onto: the item is on
  screen with its loader already terminal.
- `T16.19 vector_cached_without_raster` — counts 0/1/2, image + SVG: no buffer grows
  while the SVG is cached, and its raster appears only once it is shown and painted.
- `T16.20 cached_error_shown_only_on_navigation` — counts 0/1/2, still + truncated
  PNG: no error view on screen, the status text names the shown file, the cached
  item's error text is set, its decode ended, and stepping onto it paints the error
  view with its "Open Externally" and "Retry" buttons.
- `T16.21 cached_decode_repaints_nothing` — counts 0/1/2, a cached item with an
  embedded preview: composite count, commit count and the captured frame all
  unchanged, and its loader has no pending stages after a poll pass.
- `T16.22 cached_item_arms_no_overlay` — counts 0/1/2, a slow cached decode:
  `media_overlay_wanted()` is false for it and the shown item's overlay state is
  unchanged.
- `T16.23 promotion_shows_the_full_media` — counts 0/1/2: after `render_go_next()`
  and one composite the screen shows the full media, not the preview, and the
  adopted loader was already terminal at the step.
- `T16.24 cached_file_change_rebuilds_the_slot` — `watch-changes` on, counts 1/1/2:
  writing to a cached neighbour's file frees its buffer, and the next sync recreates
  the slot from the file on disk.
- `T16.25 cached_delete_skips_the_slot` — counts 1/1/2: `vo_mark_deleted` empties the
  slot and navigation steps over that entry.
- `T16.26 settings_counts_take_effect_at_once` — counts 0/0/2 over four stills,
  changed through the settings dialog: raising `preload-next-count` to 2 fills two
  slots without a reload, lowering it to 0 frees them and their buffers.
- `T16.27 growing_order_widens_the_window` — counts 0/3/3 over an order the walk is
  still filling: nothing is cached for an unresolved entry, the forward window is
  shorter than 3, and after `test_vo_wait_complete()` it holds 3.
- `T16.28 wrapping_forward_window` — `loop-vieworder` on, counts 0/2/2, a closed
  order: at the last entry the forward slots hold the first entries; an order still
  being walked does not wrap.
- `T16.29 preload_does_not_block_the_ui` — counts 0/1/1, a large cached fixture:
  `render_show()` returns before its decode ends and the shown item still composites.
- `T16.30 cache_array_is_the_config_size` — counts 0/8/8 over a seeded order of 12
  entries: eight forward slots, each a distinct heap-allocated path.

**Commit.**
