# Pan navigation (`pannav.c`, `pannav.h`)

A pan that lifts the media out of its pane puts the view-order neighbour beside it.
The pan steps onto that neighbour when the strip of display background between the
media and the neighbour is carried past the middle of the display area — the speed
the pan ends with counts toward that as much as the position it ends at.

## The object

`PanNav` lives inside `Window` (`_pan_navigation`), reached with `window_pannav(win)`.
It is initialized with the window and finished with it. Every device holds its own pan;
one window has one preview and one coast, shared by all of them.

| Field | Meaning |
|---|---|
| `_held` | bit per `PanDevice`: that device holds a pan either of its gates opened |
| `_navigating` | subset of `_held`: those pans may show a neighbour |
| `_side` | `-1` = the neighbour before the current entry, `+1` = the one after, `0` = none |
| `_preview` | the neighbour's `Media`, borrowed from a preload slot or created by the pan |
| `_preview_owned` | the preview was created here and is released by this object |
| `_preview_path` | `[0..1] [owned]` the path of that neighbour, while owned |
| `_rect` | the neighbour's full rect in client coordinates |
| `_shown` | `_rect` clipped to the display area |
| `_gap` | the display-background strip between the media's edge and `_rect`, clipped to the display area |
| `_shown_area` | pixels of `_shown` the media (and a description pane) do not cover |
| `_crossing` | pixels: `_gap`'s centre past the display area's centre on the neighbour's side, negative while it falls short |
| `_coasting` | the media is carrying on with the motion the last pan to let go ended with |
| `_coast_timer` | `[0..1]` the `SetTimer` id that drives the coast: the `PanNav` pointer itself, `0` while no coast runs |
| `_coast_media` | `[0..1]` the media the coast belongs to |
| `_coast_vx`, `_coast_vy` | pixels per tick of the motion left to carry |
| `_coast_period_ms` | the tick period: one screen refresh, at least `USER_TIMER_MINIMUM` |
| `_coast_last_tick` | the `app_GetTickCount64()` of the tick that last ran |
| `_coast_pan_x`, `_coast_pan_y` | the pan the coast expects the media's view to hold |

## Gates

`pannav_enabled(cfg, device)` reads one key per device: `pan-navigate-touchscreen`
(default true), `pan-navigate-mouse` (default false), `pan-navigate-touchpad`
(default true). A disabled device shows no preview and never navigates.

`pannav_coast_enabled(cfg, device)` reads `pan-coast-touchscreen`, `pan-coast-mouse`
and `pan-coast-touchpad`, all default true. The two gates are independent: a device
whose navigation gate is closed still pans, records its steps and coasts when its
coast gate is open. A device with both gates closed pans as it always did: nothing is
recorded, nothing coasts.

`pannav_pan_tracked(cfg, device)` is true when either of a device's gates is open:
only then are its pan steps recorded and its pan counted as held.

`PanNav._navigating` holds the devices whose pan has its navigation gate open.
`pannav_rails_lifted(nav)` — `_navigating != 0` — is the only source of the lifted
horizontal pan rails: every caller of a pan or zoom mutation passes it as the
`pan_free_x` argument of the view it is changing.

## Where the pan steps come from

The steps of a pan belong to the device that made them, and live in its `Gesture`
(`src/app/gesture.c`, `PanStep`: the x and y the view moved, the `app_GetTickCount64()`
of it): the touchscreen's (`TouchScreen._gesture`), the pad's
(`TouchpadMotion._gesture`) and the mouse drag's (`Input._drag`, one contact). The
ring holds one entry per millisecond of `pan-navigate-speed-window-ms`, newest at
`_speed_head`, and starts fresh when that device's pan begins.

Every step a held pan takes is recorded by `note_pan_delta` — what `transform_pan`
moved the view by, in client pixels, on both axes — with the moment it happened. A
step that moved the view nothing is recorded as well: it marks the moment the pan held
still, and the release of the device is such a step. Steps taken in the same
millisecond are one step: their x and y add up.

When the device lets go, `gesture_apply` weighs those steps and hands the result to
`pannav_pan_end` as a `PanMotion`: `sum_x`/`sum_y` are the x and y the pan moved, every
step weighed by `1 - age/window` where `age` is the milliseconds between it and the
newest step, and nothing once its age reaches `pan-navigate-speed-window-ms` (default
500); `span_ms` is the milliseconds those weighed steps cover, 0 when they all fall
inside one millisecond. `PanNav` keeps no step history of its own.

That motion gives the pan's speed: `sum_x` divided by `span_ms` is the pan's pixels per
millisecond, multiplied by the reach of a coast (`coast interval * divisor / (divisor - 1)`
milliseconds of motion, the distance a coast starting at that speed travels before it
falls under a pixel per tick), by the window's dpi (`* 96 / dpi`, so a high-dpi screen
whose gestures cover more pixels for the same finger travel carries less weight) and by
`pan-navigate-speed-weight` (default 8). Steps inside a single millisecond span no time:
their sums stand for one coast interval's motion. Its sign is the direction the pan leaned:
steps of a pan leaning left count as their opposite, so a pan that slides back before it
ends loses the speed it built up.

Only the x motion decides navigation; the y sum coasting motion carries along untouched
by `pan-navigate-speed-weight`.

The pan steps onto the neighbour when `_crossing` plus that distance is greater than
zero: the pan's own motion plus what its speed would carry it.

## Coasting: a pan that steps nowhere

A pan that ends short of the neighbour, whose device has its coast gate open and whose
pan is the last one still in hand, leaves the media moving on with the motion it ended
with, on both axes: a pan let go while another one is held coasts nowhere. `start_coast`
divides the x/y sums of the last steps by the milliseconds those steps span, weighted
the same way, scales that pixels-per-ms figure to one tick, divides each axis by
`pan-coast-inertia-divisor` and arms a `SetTimer` on the window whose period is one
screen refresh (`GetCompositionTimingInfo` through the lazy `dwmapi.dll` binding in
`src/app/dynlib/dwmapi.c`, floored at `USER_TIMER_MINIMUM`, 16 ms when DWM has no
answer). Steps inside one millisecond span no time at all: their sums stand for one
coast interval's motion. The timer's id is the `PanNav`
pointer; its `TIMERPROC` calls `pannav_coast_tick(nav, app_GetTickCount64())`. Nothing
else is needed in the window: no `WM_TIMER` handling. A self-test run arms no timer:
its tick clock is the app's own, so the ticks a test wants it calls
`pannav_coast_tick` itself.

Each tick:

- applies `velocity * elapsed / _coast_period_ms` pixels of pan, so a late tick carries
  the motion of the time that passed;
- divides the velocity by `pan-coast-inertia-divisor` to the power `elapsed / pan-coast-inertia-ms`,
  so the decay follows elapsed time and the refresh rate only decides how finely it is
  sampled;
- ends the coast when the media on screen is not the one the coast started on, or when
  both axes hold a pixel or less per tick;
- zeroes one axis's velocity when the pan the view holds is not the one the coast
  expected on that axis (the rails refused it, or somebody else moved it); the other
  axis keeps coasting.

`pannav_stop_coast(nav)` clears the timer and the state; it is called when a new pan
begins (mouse down, a finger down, a key pan), when a coast is armed over one already
running, and when the `PanNav` is finished. A `pan-coast-inertia-divisor` of 1 or less
never coasts: nothing would slow it down.

## Lifetime of a pan

- `pannav_pan_open(nav, device)` is called when a device with either gate open starts
  holding a pan: the left mouse button dragged over the media, the first finger down on
  a touchscreen, the second finger down on the pad. Several devices can hold a pan at
  the same time; each of them keeps its own steps. From then on `pannav_rails_lifted`
  answers whether the horizontal pan rails are open: they are as long as any held pan
  belongs to a device that navigates. The vertical ones stay closed, a pan navigation
  only leans sideways.
- `pannav_pan_end(nav, device, motion)` runs when that device's gesture ends: the button
  released, the last touchscreen pointer up, fewer than two fingers on the pad. The
  rails close (`transform_pan_clamp`) only when no navigating pan is left in hand, which
  snaps the media back to the closest horizontal position `pan-beyond-edges` allows
  unless that mode is `always`.
- If `_crossing` plus the ending pan's speed is above zero and `_shown_area > 0`, the
  preview is handed to the pipeline and the window navigates in `_side`; otherwise the
  preview is dropped, unless another navigating pan still stands it. A pan that steps
  nowhere repaints whenever
  the snap back moved the media or a preview was on screen: nothing else repaints it, so
  without it the media keeps showing the position the pan left it and the neighbour
  stays painted.

## The preview

`split_composite` calls `pannav_preview(nav, areas, &media_pane, &text_pane)` every
pass while a navigating pan is held; it returns true when there is something to paint, and
`pannav_paint` is called right after.

- The side comes from the pan position alone: the media's origin past its centred
  position means the neighbour before it, short of it the neighbour after. A media
  exactly centred shows nothing.
- The gap, the strip beside the media and `_crossing` are measured from the media's
  view only. Where that strip reaches no display edge — the media still covers all the
  room the neighbour could stand in, or the description pane does — the neighbour is
  not fetched or created at all, and no preview exists.
- The distance between the media's edge and the neighbour is the display background the
  zoomed media leaves in its pane: `pane.w - media.dw` with `pan-beyond-edges`
  `always`/`bounded`, half of it with `never`, and `0` when the media is at least as
  wide as the pane. The neighbour stands beyond that strip, so with `never` it appears
  at the pane edge as soon as the media moves at all, and with the other modes only once
  the media has started leaving the pane on the far side.
- `_crossing` compares twice the centre of `_gap` with twice the middle of the display
  area: for the neighbour ahead of the cursor the gap's centre is left of the middle,
  for the one behind it right of it.
- A neighbour painted on the CPU writes over the display background beside the media
  rect, so `split_composite` clears that item's background record
  (`media_background_reset`) in every pass that paints one: the pass after it repaints
  the area and the neighbour is gone.
- Every preview that goes away without a step — dropped by a pass, or by the pan that
  let go while no navigating pan is left — takes a text neighbour's pane off the screen
  (`media_preview_unplace`); a preview handed to the pipeline keeps its pane.
- The neighbour is the entry `split_cache_neighbour(split, side)` would land on: the
  nearest entry `side` steps from the cursor that is not one of the unit's own sides.
  Preload counts decide only which objects exist, not which sides have a neighbour: a
  looped order wraps, so the same entry can stand on both sides of an item. Its
  media object is taken from a preload slot if one holds it; otherwise the pan creates
  one with `media_create(..., displayed = false)`. Every pass that shows a preview
  applies the stages that decode has published: nothing else does, the preview is
  neither a side of the unit on screen nor a cache slot.
- A borrowed preview is only used while the slot it came from still holds it: a pass
  that emptied that slot, or handed the entry to the unit on screen, drops the object
  and takes or builds one again. `pannav_pan_end` checks the same before the step.
- Its view is reset to the default zoom for its kind (`config_default_zoom`) and
  vertically centred. A decode with no size yet stands for the whole pane.
- The rect's far edge sits against the gap: `left = media_x0 - gap - preview_w` for the
  previous neighbour, `left = media_x1 + gap` for the next one. Both are clipped to the
  display area, and the area counts exclude whatever the media and the unit's description
  pane cover. A unit that is only text fills its pane, and that is what "1" counts.
- Painting: a text neighbour places its pane over `_shown` at the **display area's
  size**: never fitted to the strip, since the wrap depends on the width. Its edge
  facing the media sits at the strip's edge, so the pane hangs past the display area on
  the far side. It goes to the bottom of the z order, above the media pane's swap-chain
  window (`media_preview_place` → `textview_send_to_back`). `pannav_place_preview`
  reports that the neighbour stands on a pane of its own, and then nothing is painted on
  the display background.
- Anything else is drawn by the media pane's device when it has one (`pannav_gpu_preview`,
  see below), and by the CPU when it does not. Both paths take the same `_rect` / `_shown`
  pair from the preview: the CPU composites `media_paint_preview` into
  the strips of `_shown` the media does not cover, against the media background, so
  checkerboard alpha keeps the phase the display area's top-left gives it. The neighbour's
  picture is sampled nearest, so a preview never runs a refinement pass. A neighbour with
  no picture of its own yet gets a flat plane with its filename centred in it
  (`paint_name_plane`). Videos and animations contribute only the frame already resident.

## The preview on the device

`pannav_gpu_preview(nav, gpu, &pv)` fills a `GpuPreview` for the frame the pane presents:

| Field | Meaning |
|---|---|
| `present` | the pan has a neighbour to draw |
| `x0..y1` | `[valid_if(present)]` the strip, `_shown`: the preview rect lies wholly on one side of the media rect, so it is one strip |
| `grid_w`, `grid_h` | `[valid_if(picture)]` the preview's own view grid: `_rect`'s size |
| `cell_x`, `cell_y` | `[valid_if(picture)]` the grid cell of the strip's first pixel: `_shown.left - _rect.left`, `_shown.top - _rect.top` |
| `picture` | `[0..1] [valid_if(present)]` the neighbour's picture, `NULL` for an animation with no frame yet |
| `name` | `[0..1] [valid_if(!picture)]` premultiplied ink of the neighbour's name, centred in the strip |

The picture is borrowed from the media (or from the renderer's copy of it); the name ink
is made for the pass and destroyed by the caller. `gpu_present` draws the strip after the
media and before a refinement overlay, nearest-sampled and blended against the media
background the same way the CPU does.

## Handing the preview to the pipeline

`split_cache_stage` puts an owned preview into the free slot of its entry; when no
slot is free it is held in `MediaSplit._staged`, which `split_cache_take` consumes on
the navigation and `split_cache_sync`/`split_cache_clear` release. `drop_preview`
does the same when the pan ends without a step: an object the cache cannot take is
destroyed.

## Test hooks

`test_pannav_active`, `test_pannav_holds(nav, device)`, `test_pannav_side`,
`test_pannav_preview_path`, `test_pannav_preview_media`, `test_pannav_rects`,
`test_pannav_coasting`. The step history of a device's pan is read through
`test_gesture_step_slots(gesture)` and `test_gesture_step_count(gesture)`
(`gesture.h`).
