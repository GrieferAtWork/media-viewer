# Pan navigation (`pannav.c`, `pannav.h`)

A pan that lifts the media out of its pane puts the view-order neighbour beside it.
When the pan ends with more of the neighbour on screen than of the media, the window
steps onto that neighbour.

## The object

`PanNav` lives inside `Window` (`_pan_navigation`), reached with `window_pannav(win)`.
It is initialized with the window and finished with it.

| Field | Meaning |
|---|---|
| `_active` | a pan of an enabled device is in progress |
| `_side` | `-1` = the neighbour before the current entry, `+1` = the one after, `0` = none |
| `_preview` | the neighbour's `Media`, borrowed from a preload slot or created by the pan |
| `_preview_owned` | the preview was created here and is released by this object |
| `_preview_path` | `[0..1] [owned]` the path of that neighbour, while owned |
| `_rect` | the neighbour's full rect in client coordinates |
| `_shown` | `_rect` clipped to the display area |
| `_shown_area` | pixels of `_shown` the media (and a description pane) do not cover |
| `_media_area` | pixels of the current media inside the display area |

## Gates

`pannav_enabled(cfg, device)` reads one key per device: `pan-navigate-touchscreen`
(default true), `pan-navigate-mouse` (default false), `pan-navigate-touchpad`
(default true). A disabled device pans as it always did: no preview, no navigation.

## Lifetime of a pan

- `pannav_note_pan` is called when a pan of an enabled device starts — the left mouse
  button held over the media, the first finger down on a touchscreen, the second finger
  down on the pad. It is a no-op when already active. It opens the pan rails
  (`transform_pan_free_begin`) and puts the media pane's device aside
  (`render_gpu_suspend`), because previews are composited on the CPU.
- `pannav_end_pan` runs when the gesture ends: the button released, the last touchscreen
  pointer up, fewer than two fingers on the pad. It closes the rails
  (`transform_pan_free_end`), which snaps the media back to the closest position
  `pan-beyond-edges` allows unless that mode is `always`.
- If `_shown_area > _media_area`, the preview is handed to the pipeline and the
  window navigates in `_side`; otherwise the preview is dropped and the device resumes.

## The preview

`split_composite` calls `pannav_preview(nav, areas, &media_pane, &text_pane)` every
pass while a pan is active; it returns true when there is something to paint, and
`pannav_paint` is called right after.

- The side comes from the pan position alone: the media's origin past its centred
  position means the neighbour before it, short of it the neighbour after. A media
  exactly centred shows nothing.
- The neighbour is the entry `split_cache_neighbour(split, side)` would land on. Its
  media object is taken from a preload slot if one holds it; otherwise the pan creates
  one with `media_create(..., displayed = false)`.
- Its view is reset to the default zoom for its kind (`config_default_zoom`) and
  vertically centred. A decode with no size yet stands for the whole pane.
- The rect touches the media's edge: `left = media_x0 - preview_w` for the previous
  neighbour, `left = media_x1` for the next one. Both are clipped to the display area,
  and the area counts exclude whatever the media and the unit's description pane cover.
  A unit that is only text fills its pane, and that is what "1" counts.
- Painting: a text neighbour places its pane over `_shown` and sends it to the bottom
  of the z order (`media_preview_place` → `textview_send_to_back`). Anything else is
  composited with `media_paint_preview` into the strips of `_shown` the media does not
  cover, against the media background, so checkerboard alpha keeps the phase the
  display area's top-left gives it. A neighbour with no picture of its own yet gets a
  flat plane with its filename centred in it (`paint_name_plane`). Videos and
  animations contribute only the frame already resident.

## Handing the preview to the pipeline

`split_cache_stage` puts an owned preview into the free slot of its entry; when no
slot is free it is held in `MediaSplit._staged`, which `split_cache_take` consumes on
the navigation and `split_cache_sync`/`split_cache_clear` release. `drop_preview`
does the same when the pan ends without a step: an object the cache cannot take is
destroyed.

## Test hooks

`test_pannav_active`, `test_pannav_side`, `test_pannav_preview_path`,
`test_pannav_preview_media`, `test_pannav_rects`.
