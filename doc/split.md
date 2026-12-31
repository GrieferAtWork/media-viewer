# The split-screen unit

`src/app/split.c`, `src/app/split.h`

A media file and its description file of the same name sitting directly beside it
in the media view-order is one unit: the media fills one pane of the display area,
the description fills the other. Which names count as descriptions is the
`split-text-pattern` config key; with `split-layout` set to `none` there is no
unit at all and every file stays a separate item.

`split.c` is the window's display pipeline: one `MediaSplit` per window. `render.c`
supplies its storage, `split_init(split, window)` prepares it and it is kept across navigations.
It holds the two `Media` objects of the
unit on screen - side A in the media pane, side B in the other - each with its own
loader thread, so both files decode at the same time, plus the *backdrops*: the
media objects of the unit this one replaced, which keep painting their panes until
the sides that replace them have something to show. `MediaSplit` owns the unit, the
separator and the pane rectangles; `input.c` moves the separator.

## State

```c
typedef struct CachedItem {             /* one preload slot */
    char*  _path;    /* [0..1] [owned] the view-order entry, NULL in an empty slot */
    Media* _media;   /* [0..1] [owned] the object decoding it; NULL in an empty slot */
} CachedItem;

typedef struct PreloadCache {
    CachedItem* _slots;  /* [1..1] [owned] [0.._count] nearest neighbour first */
    int         _count;  /* slots the cache has: never more than the config count */
} PreloadCache;

typedef struct MediaSplit {            /* members are private to split.c (_) */
    Window*    _owner_window; /* [1..1] [const] the window the panes are painted into */
    ViewOrder* _order;        /* [1..1] [const] the order the unit is read from */
    Media*     _a;         /* [0..1] [owned] the media object of side A */
    Media*     _b;         /* [0..1] [owned] the media object of side B */
    Media*     _prev_a;    /* [0..1] [owned] side A of the unit this one replaced */
    Media*     _prev_b;    /* [0..1] [owned] likewise for side B */
    char*      _item;      /* [0..1] [owned] the entry on the pipeline, NULL before
                            * the first split_show */
    char*      _a_path;    /* [0..1] [owned] the file _a decodes */
    char*      _b_path;    /* [0..1] [owned] the file _b decodes */
    char*      _left_path; /* [0..1] [owned] the file the side A object the cursor
                            * left decodes; NULL before the first navigation */
    PreloadCache _cache_prev; /* the entries behind the cursor, decoded in advance */
    PreloadCache _cache_next; /* the entries ahead of it */
} MediaSplit;
```

## The unit

| state | means |
|---|---|
| `split_init(split, window)` / `split_clear(split)` / `split_fini(split)` | prepare the caller's storage / release the unit's media objects, both backdrops, the item and the two paths, leaving the pipeline usable / clear the unit and end the instance |
| `split_show(split, item)` | put the entry `item` on the pipeline; an entry already in the unit on screen changes nothing |
| `split_reload(split)` | the unit already on the pipeline read from the start: the same two files, each side a new `Media` with a new loader thread taking over the view of the side it replaces, the retired sides kept as backdrops |
| `split_recompose(split)` | re-composite each side of the unit that has layers, with the visibility that side's media now holds |
| `split_poll(split)` | re-read the order around the entry and apply every stage the pipeline holds; true when something on screen changed |
| `split_harvest_frames(split)` | take the frame each side's playback produced, the retired sides included; true when a frame changed |
| `split_active(split)` | the unit is shown side by side: both sides exist and side B carries no error of its own |
| `split_side_a(split)` / `split_side_b(split)` | the `Media` of each side, NULL when that side is absent |
| `split_shown_a(split)` / `split_shown_b(split)` | the media painting each pane: the unit's own side once it has something to show, otherwise the backdrop, otherwise NULL |
| `split_shown_pane(split)` | the media whose Scintilla pane is open: side B's in a unit, side A's for a text file on its own |
| `split_side_a_path(split)` / `split_side_b_path(split)` | the two files of the unit, NULL when there is none; side A is the media, its basename is the title bar text (`doc/rendering.md`) |
| `split_item_path(split)` | the entry the cursor is on |
| `split_item_in_unit(split, path)` | `path` is one of the two files of the unit on screen |

`partner_index()` looks at the resolved entry `+1` from the item, then the one at
`-1`, and accepts it only when it is inside the list, resolved, exactly one of the
two names matches `split-text-pattern`, and the stems (the name without its
extension) match case-insensitively - the directories are not compared, so the two
files of a unit may sit in different ones. Side B is whichever file matches the pattern,
side A the other. With `split-layout` `none` no unit is ever found, and an item
with no partner is side A alone. The description has to be in the order to be a
neighbour, so every item of the default `split-text-pattern` is also an item of the
default `view-order-pattern`.

The view order fills in lazily, so `split_poll(split)` runs on every composite pass —
through `render_poll()` at a frame boundary and through `render_apply_stages()` on a
repaint for any other reason (`doc/rendering.md`). `sync_unit` re-creates a side only
when its path differs: a side that stays the same keeps its `Media`, its pixels, its zoom
and its playback.
`split_reload()` calls it with `restart` set: every side of the unit under the
cursor is then rebuilt from its first byte, each new `Media` inheriting the zoom,
the pan and the zoom rule of the side it replaces (`media_inherit_view()`), the
sides on screen behind them as backdrops.

## Backdrops

The whole rule, per pane: `A` is the media pane, `B` the pane of side B, `CURR.X`
the side of the unit on screen, `PREV.X` the media object of the unit that side
replaced - its *backdrop*.

```
unit under the cursor is (a, b), per pane X in {A, B}:
    the side did not change                CURR.X stays as it is
    new side and CURR.X has something to display
        CURR.X becomes the pane's backdrop: side A takes the preload slot its
        entry sits in and keeps decoding, side B becomes `_prev_b` with its
        decode abandoned
    otherwise
        CURR.X is destroyed                   PREV.X keeps painting the pane until
                                            the new side has something to display

at every composite, per pane X in {A, B}:
    CURR.X has something to display        paint CURR.X, release PREV.X; while the item
                                           only shows a preview of itself, the "Loading..."
                                           text goes on top of it
    CURR.X is absent                       release PREV.X: no pane for X
    otherwise                              paint PREV.X, draw CURR.X's "Loading..." over it
    nothing painted, a side decoding       blank area plus that side's "Loading..."
    nothing painted, no side decoding      the display area is empty
```

The "Loading..." text of a pane whose media rect the device draws is handed to the
pane as its overlay before the composite runs, not lettered into the scene
(`doc/gpu.md`).

"has something to display" is `media_item_present(m)`: pixels, a video frame, a
vector raster, a text pane, or the error text in their place - true only once
something of the item has actually reached it.

A backdrop painting a pane does not own the frame boundary. `render_paced_media()`
gives the UI thread's timing to the unit's own side while its playback runs, so a
video decodes and takes frames while the media it replaced still fills the pane
(`doc/rendering.md`).

The first block is `set_pair()`, reached from `split_show()`, `split_reload()` and
`split_poll()` through `sync_unit`, which re-reads the order and calls it only when a
file differs. A side that is replaced is polled first, then
`media_remember_position()` writes where its playback or reading stopped to the
window's position store (`doc/posstore.md`) before the object that takes its place is
created. The second is `adopt_panes()` plus `painted_side()` at the top of
`split_composite()`; an empty display area is `split_composite()` returning false, and
`render.c` then paints the display background and the status text there
(`doc/rendering.md`).

## Preloading

The entries around the cursor are decoded ahead of time (`split_cache.c`), so a step left or right
lands on a media object that already exists. `_cache_next` slot `i` holds the `i + 1`-th file
ahead of the cursor that the unit on screen does not own, `_cache_prev` slot `i` the `i + 1`-th
file behind it. The media object the cursor left takes the slot its own entry sits in:
the nearest prev slot after a step right, the nearest next slot after a step left;
that object is what paints the media pane while side A decodes (`split_cache_backdrop()`),
and it keeps decoding in its slot; an error view it paints carries no controls, since those
belong to the item on screen. A text item is never the media pane's backdrop:
it has no media to show.

`split_cache_sync()` realigns both caches with the cursor before anything else: every
held object moves to the slot its entry now sits in, so sliding the cursor keeps
the objects inside the window instead of destroying them.

| | |
|---|---|
| which entry a slot wants | `vo_entry_at(order, dir, at)` (`doc/vieworder.md`) walked from the cursor until `count` files are found: unresolved entries are stepped over, wrapping past an end happens only once the order is closed and `loop-vieworder` is on |
| a file already owned by the unit | never put in a slot and never counted: it is stepped over, so `preload-next-count` 2 covers both files of the next pair. `held_by_pipeline()` covers both sides and both backdrops |
| an entry both windows reach (a wrapped order) | decoded once, in the cache that already holds it; the other slot stays empty |
| an entry that left the window | its slot is emptied |
| starting a decode | only when `preload-threads` is above 0 and fewer than that many cached loaders hold a worker, nearest slot first; a slot stays empty until a worker frees |
| a worker claim | a still image hands its worker back when the decode ends; a cached video keeps one for as long as it is cached (its loader is its decoder and its pump); a cached animation keeps one while its frames are still being read |
| what a cached item does | nothing on screen: it is created with `displayed` false, so it composites never, arms no overlay, posts no `WM_APP` and its harvested stages are not a change (`cache_poll()` in `split_poll()`); an item the cursor leaves behind gets the same through `media_set_displayed(m, false)`, which also hides its error-view controls. A text item keeps its document in `Media._text` until its pane is first placed (`doc/media.md`) |
| navigation onto a cached entry | `split_cache_take()` removes the object from its slot, gives a layered picture the visibility the store holds for that file - or the file's own when nothing is stored - and recomposes only when that changes something (`media_layers_restore()`, `doc/media.md`), `media_set_displayed(m, true)` re-claims a worker for it, re-opens the text document it held and resets its view to the configured default zoom rule. Both sides of the new unit are taken out of the slots before the leaving side takes its slot |
| the leaving side fits no slot | it becomes `_prev_a` and its decode is abandoned |
| the counts changing | `cache_reserve()` sizes both caches to `preload-prev-count` / `preload-next-count`; slots past the count are destroyed, a count of 0 allocates nothing |
| a pan preview | `split_cache_neighbour(split, dir)` names the entry a step in `dir` lands on - the nearest one `dir` steps from the cursor that is not one of the unit's own sides, whichever cache or backdrop holds its object; `split_cache_find()` returns the object already decoding it, `split_cache_put()` puts a pan-made object into that entry's free slot |
| a preview the pan steps onto but no slot can hold | `split_cache_stage()` keeps it in `_staged`; `split_cache_take()` consumes it, `split_cache_sync()` and `split_cache_clear()` release it (`doc/pannav.md`) |

`split_preload_sync(split)` (the UI thread only) is called when navigation changes,
when either count changes, and when a cached loader parked its worker
(`LOADER_NUDGE_PRELOAD`, `doc/rendering.md`). When a watched file changes or is
deleted, `react_to_change()` calls `split_cache_drop(split, path)` and syncs
immediately after.

## The panes

`split_rects(split, areas, &media, &text)` divides the display area of `areas` (the
client area and the control-bar band, `doc/rendering.md`). false when there is no
unit or the display area is empty - then `media` is the whole area and `text` is
empty. The ratio clamp below keeps the boundary at least one pixel inside the
display area, so neither pane is empty unless it is one pixel wide along the split
axis. Both panes start as the whole display area - its origin and size - and the
layout carves the separator out of that box.

| layout | media pane | side B's pane | separator measured from |
|---|---|---|---|
| `left-right` | left, width `b` | right of `b` | left edge of the display area |
| `right-left` | right of `b` | left, width `b` | left edge of the display area |
| `top-bottom` | top, height `b` | bottom of `b` | top edge of the display area |
| `bottom-top` | bottom of `b` | top, height `b` | top edge of the display area |
| `none` | no unit: the display area is one pane | — | — |

`b = (int)(ratio * span + 0.5)`, with `span` the display area width for the
horizontal layouts and the display area height for the vertical ones. `ratio` is
`split-separator` from the config, clamped to `[limit, 1-limit]` (`limit` =
`split-separator-limit`) and, inside that, to `[1/span, (span-1)/span]` so a
boundary always keeps at least one pixel of each pane and stays grabbable.

Everything a media item does - its transform, its rasterizer, its overlays -
works in **pane-local** coordinates: `split_composite()` hands each side its
`PaneRect`, and `media_composite()` calls `transform_note_area(&view, pane->w,
pane->h)`, translating the resulting rect by `pane.x`/`pane.y` before drawing into
the composite.

`split_media_pointer(split, x, y, &lx, &ly)` converts a client-area pointer into the
media pane's coordinates, clamped to the pane. The wheel zoom uses it, so a
pointer over the description zooms the media as if it were at the nearest pane
edge.

## The separator

`split_separator_grab(render_split(), x, y)` is true when the pointer is within
`SEPARATOR_GRAB_LOGICAL` (4 logical px, DPI-scaled) of the boundary and inside
the display area. `input_handle_mouse_down` tries it before starting a pan drag;
while it is held, `input_handle_mouse_move` calls
`split_separator_drag(render_split(), x, y)`,
which clamps the pointer to the span and writes the ratio `at / span` - clamped
as above - into the `split-separator` config key. `input_handle_mouse_up` and
`input_handle_capture_lost` end the drag.

`split_separator_auto(render_split())` - the `CMD_AUTO_SEPARATOR` command,
default-bound to `double_click_on_split_divider` - ends any separator drag in
progress (the press of the double click that triggered it holds the separator)
and puts the separator where the
media pane's shape equals the aspect ratio of the media painting it
(`media_natural_size()`), so the bars around that media are as small as the range
allows. The matching pane is the display area's height times `mw / mh` wide for the horizontal
layouts and its width times `mh / mw` high for the vertical ones; `right-left` and
`bottom-top` store the complement of that ratio. It is clamped to
`[limit, 1-limit]` with `limit` the larger of `split-separator-auto-limit` and
`split-separator-limit`, and the one-pixel guard of `split_rects` still applies.
Without a unit on screen or without a media size there is nothing to move.

`split_separator_cursor(render_split())` returns `IDC_SIZEWE` for the horizontal layouts and
`IDC_SIZENS` for the vertical ones; `input_cursor_at()` uses it for
`WM_SETCURSOR`, so the pointer over the boundary shows the resize cursor of the
split axis and the arrow everywhere else. While a separator drag is held,
`input_cursor_at()` answers the resize cursor for every point; a held press
anywhere else in the display area answers `IDC_SIZEALL`, the four-way pan arrow.

## The description

The description is a media item like any other: the `Media` that decodes the
`.txt` and owns the Scintilla pane it fills. `split_composite()` computes the two
panes and calls `media_place_pane(side_b, &text)`; a pane of zero size is hidden,
and a side with no document of its own places no pane at all. When the pane cannot
hold the document the item carries an error text instead, `split_active()` goes
false and the media takes the whole display area. A pipeline whose only side is the
description - a `.txt` with no media partner - composites that item across the
whole display area.

## Navigation

`render_step(render, delta)` in `render.c` moves the cursor by one entry; when that entry is
part of the unit on screen it moves again, so a pair is one navigation step. With
nothing beyond the unit the cursor returns to where the step started and
prev/next do nothing. `render_go_prev()`/`render_go_next()` are the one-step entry
points; the path the step landed on, or NULL, is what `render_step` returns.

## Self-test observables

| function | proves |
|---|---|
| `test_split_side_b_error(render_split())` | side B's error text, empty when there is none |
| `test_split_has_no_backdrop(render_split())` | every pane is painted by the unit's own side |
| `test_split_wait_idle(render_split())` | every decode the pipeline holds is at rest |
| `test_split_wait_loaded(render_split())` | all decodes waited for and their stages applied |
| `test_split_cached_side(render_split(), delta)` | the cached media object `delta` steps from the cursor (`delta < 0` behind), NULL when that slot is empty |
| `test_split_cached_path(render_split(), delta)` | the entry that slot wants, NULL when it wants nothing |
| `test_split_cached_count(render_split(), &prev, &next)` | how many slots of each cache hold an object; the return value is their total |
| `test_split_cached_running(render_split())` | how many cached decodes still hold a loader worker |
| `test_split_wait_cached(render_split(), ms)` | every cached decode has come to rest: its decode ended and either its worker is back in the pool or its loader still has a pump to run |

## Fixtures

| name | shape | used by |
|---|---|---|
| `pair.png` / `pair.txt`, `PairCaps.PNG` / `paircaps.txt`, `lonely.png` / `other.txt` | 120x90 seed 31, 60x40 seed 32, 24x20 seed 33 with the `.txt` descriptions beside them - the pairs, the case-insensitive pair and the mismatched names | T11.13-T11.18, T11.20-T11.22, T11.24, T11.33, T11.34 |
| `wrappair.png` / `wrappair.txt`, `scrollpair.png` / `scrollpair.txt` | 48x32 seed 34 with one 690-character line, and 60x40 seed 35 with 200 lines | T11.19, T11.20, T11.21 |
| `mdpair.png` / `mdpair.md` | 40x30 seed 36 beside a 15-byte `# heading\nbody\n` | T11.29, T11.30 |
| `tallpair.png` / `tallpair.txt`, `widepair.png` / `widepair.txt` | 900x1200 seed 37 and 1200x300 seed 38, each with its description: media whose shape pulls the separator away from the centre | T11.37, T11.38, T11.41 |
| `media1200x600.ppm` / `media1200x600.txt` | 1200x600 seed 9 beside `the description beside the picture\n` | T11.28, T11.33, T11.34 |
