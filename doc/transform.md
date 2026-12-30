# Zoom and pan (`src/app/transform.c`)

Where the media sits on screen. Every view is one object, entirely in whole
numbers:

```c
typedef struct Transform {
    ZoomMode  _mode;            /* ZOOM_FIT / ZOOM_FILL / ZOOM_HUNDRED / ZOOM_AUTO_FIT / ZOOM_CUSTOM */
    long long _zn, _zd;         /* the custom zoom, reduced */
    long long _pan_x, _pan_y;   /* device pixels off the pane centre */
    int _media_w, _media_h;     /* the media, in its own pixels */
    int _pane_w, _pane_h;       /* the pane the media is fitted to */
    int _paint_limit;           /* largest displayed side the handler can draw */
} Transform;
```

The caller allocates the object (static, stack or heap) and initializes it with
`transform_init()`. `media.c` owns the view of the media's pane and passes it to
every transform call through `media_view(render_media())`; the `_` members are touched only
inside `transform.c`. A caller can create as many views as it wants, each with
its own zoom and pan.

`transform_note_area(t, w, h, pan_free_x)` sets the pane. For a split-screen unit it is the
**media pane**, not the whole display area (`doc/split.md`): Fit/Fill, the rails and
`transform_rect()` all work in pane-local coordinates, and the composite
translates the resulting rect by the pane's origin before drawing. A pane of
zero width or height counts as zoom `1/1`.

Zoom is the reduced rational `zn / zd`, and all view arithmetic is integer — a
53-bit mantissa cannot hold the products exactly at the sizes this model reaches.
Two presses of `+` with `zoom-step = 0.15` is exactly `1.15^2 = 529/400`, and the
displayed size is `round(src * zn / zd)` by integer division. `zoom-step` is read
from the .ini as a double and recovered as an exact rational (`0.15` → `3/20`).

## Effective zoom

| mode | zoom |
|---|---|
| `ZOOM_FIT` | `min(pane_w/media_w, pane_h/media_h)` |
| `ZOOM_FILL` | `max(pane_w/media_w, pane_h/media_h)` |
| `ZOOM_HUNDRED` | `1/1` |
| `ZOOM_AUTO_FIT` | `max(min(pane_w/media_w, pane_h/media_h), 1/1)` |
| `ZOOM_CUSTOM` | `_zn / _zd` (set by `+`, `-`, the wheel, the middle-button hold or a pad pinch) |

Fit/Fill are recomputed from the pane every time it is queried, so resizing the
window changes them automatically. Auto-fit is Fit capped at `1/1`: the whole
media is always visible, and one smaller than the pane keeps its own pixels. It
is reached only through the `default-zoom-image` / `default-zoom-animation` /
`default-zoom-video` config keys and `transform_set_mode(t, mode)`, which takes any
of the four rules and clears the pan. `transform_cycle_mode()` walks
fit → fill → 100% → fit, stepping out of auto-fit into Fit on the first press.

## Rails

Two limits keep the arithmetic exact:

- **`ZOOM_MAG_LIMIT` (1<<30)**: when a numerator or denominator grows past it, the
  ratio is re-expressed with a denominator of at most `ZOOM_QUOT_DEN` (1000). A
  ratio that is itself past the limit is capped, since no zoom beyond it can be
  displayed.
- **`DISPLAY_LIMIT` (1<<27)**: a displayed side never exceeds it. Past that point
  the visible pixels are identical - only the clipped rect is ever sampled - and
  a destination cell's weights (which add up to the displayed area, times at most
  255) would no longer sum inside 64 bits. `1<<27` is the largest side for which
  `255 * side * side` still fits.

`transform_note_media(t, w, h, paint_limit, pan_free_x)` sets the size the view is zoomed
against — for a preview that is the media's own resolution rather than the size of the
pixels on screen — and the largest displayed side the handler showing the media can
produce: `DISPLAY_LIMIT` for a handler sampling
resident pixels, its rasterizer's range for one that rasterizes on demand (svg:
`SVG_RASTERIZER_RANGE`, 1<<20, because nanosvg's fixed point counts 1024ths of a
device pixel in an `int`).

`rational_less()` compares two ratios exactly without ever widening: equal
integer parts are stripped and the proper remainders are compared inverted, which
makes both denominators smaller at every step.

## Limits on zoom

- **Minimum**: with `pan-beyond-edges` `bounded` or `never`, a media bigger than its
  pane may not shrink below Fit; a media smaller than its pane stops at `1/1`. With
  it `always`, the shortest side may shrink to exactly one pixel:
  `1 / (2 * min(media_w, media_h))` - at that ratio `round(shorter * 1/(2*shorter))`
  is 1, and one step further would round to 0.
- **Maximum**: the longer displayed side is the media's paint limit.

A zoom step that clamps to the value it already had leaves the mode untouched:
zooming out at Fit with clamping on stays `ZOOM_FIT`, not `ZOOM_CUSTOM`.

## Rectangle

```
origin = (pane_w/2 + pan_x - dw/2,  pane_h/2 + pan_y - dh/2)
rect   = [origin, origin + (dw, dh))
```

`pan-beyond-edges` decides how far the media rect may move. With `bounded` it never
leaves its pane: the origin is clamped to `[min(0, pane_w - dw), max(0, pane_w - dw)]`
(likewise for y), so media bigger than the pane always covers it and smaller media
stays inside it. `never` clamps the same way on every axis the media covers, and
pins every axis it does not cover to the exact centre of the pane: the origin there is
`pane_w/2 - dw/2`, so the pan on that axis is always 0 — a Fit portrait media in a
landscape pane stays horizontally centred however hard it is dragged. The pan is
clamped wherever it changes — key press, drag, zoom step, resize. Bars at the sides are
still display background when Fit does not fill the pane. With `always` the media
may be dragged entirely out of view, and then nothing is drawn; the origin is pinned to
the range an `int` can hold (`[INT_MIN, INT_MAX - dw]`), so the reported rect stays well
formed.

Every pan mutation — `transform_pan`, `transform_note_media`, `transform_note_area`,
each zoom step — takes `pan_free_x` from its caller: false keeps both rails closed,
true lifts the horizontal ones and leaves the vertical ones closed. The lifted rails
belong to the gesture, never to the view: `pannav_rails_lifted(nav)` is true exactly
while a pan-navigate gesture is held, and each caller passes it.
`transform_pan_clamp(view)` closes the horizontal rails again, leaving the media at the
closest position the mode allows, and returns whether it moved.
`transform_pan_get(view, &x, &y)` reads the pan the rails left in place. doc/pannav.md.

## Steps

- **`+` / `-`** multiply the zoom by `(sn + sd) / sd` and `sd / (sn + sd)` where
  `sn/sd` is `zoom-step`, keeping the media centre where it is.
- **Wheel** does the same step anchored at the cursor: the media pixel under the
  cursor is computed before and after the step from the displayed sizes (`new_dx
  = round((anchor - x0) * D1 / D0)`, `D0`/`D1` being the size before and after)
  and the pan is set so that pixel stays under the cursor.
  A notch is `WHEEL_DELTA` units; a message carrying several notches (a fast
  scroll) applies one step per notch, in one repaint. The wheel zooms only an item
  the composite can draw - decoded pixels or vector geometry - so a text item and
  an item still loading are unaffected.
- **`transform_zoom_ratio(t, num, den)`** multiplies the zoom by `num/den`: no step,
  no anchor, the media centre stays put. **`transform_zoom_ratio_about(t, x, y, num,
  den)`** applies the same factor held about the client point `(x, y)`, using the
  same anchor arithmetic as the wheel. These are the continuous zoom of a touchpad
  pinch (`doc/touchpad.md`); a factor of 1 leaves the mode alone and the rails and
  the zoom floor still apply.
- **`transform_zoom_about_pointer_dy(t, x, y, dy)`** is the middle-button zoom: the
  factor is `1 - dy * middle-zoom-step` (`dy` device pixels of vertical pointer
  movement, negative = up = in), taken as an exact rational of the .ini decimal and
  applied about the point the hold began at. A movement large enough to drive the factor to zero or
  below is clamped to a factor of 1.
- **Pan delta** is `round(displayed_size * zoom-step)` per axis, minimum 1 pixel
  and capped at `INT_MAX`, so a pan moves the same fraction of the media at every
  zoom. Each key moves one axis only. WASD steers the *view*: `A` looks further left,
  media right. With `pan-invert` the sign of the delta is reversed, so `A` slides
  the media left. A drag instead moves the media with the pointer; the press takes mouse capture, so
it keeps working while the pointer is outside the window.

`transform_reset(t, mode)` runs when a *different* file becomes the item: it
restores the mode `media.c` took from the key of the media's class
(`config_default_zoom(kind, animated)` — video, animation, image) and clears the pan.
A preview promoted to the full media keeps its view, as does a resize.

`transform_copy(dst, src)` transfers the zoom rule, the zoom, the pan and the media
and pane sizes they were computed from to another view, so a media object rebuilt
for a file already on screen displays it exactly as its predecessor did.

## Tests

T6.1–T6.7, T6.13–T6.17, T6.19, T6.23, T6.28–T6.31, T6.34, T6.40, T6.42, T6.44, T6.46, T6.47 — modes,
rationals, rails, clamping, wheel anchoring, pan steps, independent views. See
`doc/selftest.md`.
