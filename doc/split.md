# The split-screen unit

`src/app/split.c`, `src/app/split.h`

A media file and its description file of the same name sitting directly beside it
in the media view-order is one unit: the media fills one pane of the media area,
the description fills the other. Which names count as descriptions is the
`split-text-pattern` config key; with `split-layout` set to `none` there is no
unit at all and every file stays a separate item.

`split.c` builds one `MediaSplit` object per window (`render.c` creates it with
the window handle and a pointer to that window's `ViewOrder`). It wraps two
`Media` objects - the media side and the description side - each with its own
loader thread, so both files decode at the same time. `MediaSplit` owns the unit,
the separator and the pane rectangles; `input.c` moves the separator.

## The unit

| state | means |
|---|---|
| `split_set_item(split, path)` | the cursor is on this view-order entry; the unit is computed for it and any description is dropped |
| `split_refresh(split)` | re-read the order around the entry; true when the unit changed |
| `split_active(split)` | a unit exists and its description is not an error |
| `split_has_media(split)` | the media pane is driven by this split |
| `split_media_path(split)` / `split_text_path(split)` | the two files of the unit, NULL when there is none |
| `split_item_path(split)` | the entry the cursor is on |
| `split_item_in_unit(split, path)` | `path` is one of the two files of the unit on screen |

`find_unit()` looks at the resolved entry `+1` from the cursor, then the one at
`-1`. `partner_index()` accepts it only when it is inside the list, resolved,
exactly one of the two names matches `split-text-pattern`, and the stems (the name
without its extension) match case-insensitively. The media side is whichever file
does not match the pattern. With `split-layout` `none` no unit is ever found. The
description has to be in the order to be a neighbour, so every item of the default
`split-text-pattern` is also an item of the default `view-order-pattern`.

The view order fills in lazily, so `render_poll()` calls `split_refresh(split)`
on every composite pass. When the unit changes, the media side is re-queued
(`render_show(split_item_path(split))`).

`split_destroy(split)` releases the two media objects, the item and the two paths.
`window_close()` does it through `render_shutdown()`.

## The panes

`split_rects(split, client_w, media_bottom, &media, &text)` divides the media area.
false when there is no unit or the area is empty - then `media` is the whole area.
A pane can be empty: a separator ratio of 0.0 or 1.0 collapses one of them.

| layout | media pane | text pane | separator measured from |
|---|---|---|---|
| `left-right` | left, width `b` | right of `b` | left edge of the area |
| `right-left` | right of `b` | left, width `b` | left edge of the area |
| `top-bottom` | top, height `b` | bottom of `b` | top edge of the area |
| `bottom-top` | bottom of `b` | top, height `b` | top edge of the area |
| `none` | no unit: the media area is one pane | — | — |

`b = (int)(ratio * span + 0.5)`, with `span` the area width for the horizontal
layouts and the area height for the vertical ones. `ratio` is
`split-separator` from the config, clamped to 0.0..1.0.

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
the media area. `input_handle_mouse_down` tries it before starting a pan drag;
while it is held, `input_handle_mouse_move` calls
`split_separator_drag(render_split(), x, y)`,
which clamps the pointer to the span and writes `(double)at / span` into the
`split-separator` config key. `input_handle_mouse_up` and
`input_handle_capture_lost` end the drag.

`split_separator_cursor(render_split())` returns `IDC_SIZEWE` for the horizontal layouts and
`IDC_SIZENS` for the vertical ones; `input_cursor_at()` uses it for
`WM_SETCURSOR`, so the pointer over the boundary shows the resize cursor of the
split axis and the arrow everywhere else.

## The description

The description is a media item like any other: `split_text_media(split)` is the
`Media` that decodes the `.txt` and owns the Scintilla pane it fills.
`split_composite()` computes the two panes and calls `media_place_pane(text_media,
&text)`; a pane of zero size is hidden. When the pane cannot hold the document the
item carries an error text instead, `split_active(render_split())` goes false and the media takes
the whole area.

## Navigation

`step_unit(delta)` in `render.c` moves the cursor by one entry; when that entry is
part of the unit on screen it moves again, so a pair is one navigation step. With
nothing beyond the unit the cursor returns to where the step started and
prev/next do nothing. `render_go_prev()`/`render_go_next()` are the entry points.

## Self-test observables

| function | proves |
|---|---|
| `test_split_text_error(render_split())` | the description's error text, empty when there is none |
