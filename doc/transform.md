# Zoom and pan (`src/app/transform.c`)

Where the media sits on screen. Every view is one object, entirely in whole
numbers:

```c
typedef struct Transform {
    ZoomMode  _mode;            /* ZOOM_FIT / ZOOM_FILL / ZOOM_HUNDRED / ZOOM_AUTO_FIT / ZOOM_CUSTOM */
    long long _zn, _zd;         /* the custom zoom, reduced                  */
    long long _pan_x, _pan_y;   /* device pixels off the area centre         */
    int _media_w, _media_h;     /* the media, in its own pixels              */
    int _area_w, _area_h;       /* the area the media is fitted to           */
    int _paint_limit;           /* largest displayed side the handler can draw */
} Transform;
```

The caller allocates the object (static, stack or heap) and initializes it with
`transform_init()`. `media.c` owns the view of the media area and passes it to
every transform call through `media_view(render_media())`; the `_` members are touched only
inside `transform.c`. A caller can create as many views as it wants, each with
its own zoom and pan.

`transform_note_area(t, w, h)` sets that area. For a split-screen unit it is the
**media pane**, not the whole media area (`doc/split.md`): Fit/Fill, the rails and
`transform_rect()` all work in pane-local coordinates, and the composite
translates the resulting rect by the pane's origin before drawing. An area of
zero width or height counts as zoom `1/1`.

Zoom is the reduced rational `zn / zd`. Nothing about the view is ever derived
from a floating-point value: at the sizes this model reaches a 53-bit mantissa
cannot hold the products exactly, so a displayed side, an origin or a pan is
computed with integers only. Two presses of `+` with `zoom-step = 0.15` is
exactly `1.15^2 = 529/400`, and the displayed size is `round(src * zn / zd)` by
integer division. `zoom-step` is read from the .ini as a double and recovered as
an exact rational (`0.15` becomes `3/20`, not `0.14999999999999999`).

## Effective zoom

| mode | zoom |
|---|---|
| `ZOOM_FIT` | `min(area_w/media_w, area_h/media_h)` |
| `ZOOM_FILL` | `max(area_w/media_w, area_h/media_h)` |
| `ZOOM_HUNDRED` | `1/1` |
| `ZOOM_AUTO_FIT` | `max(min(area_w/media_w, area_h/media_h), 1/1)` |
| `ZOOM_CUSTOM` | `_zn / _zd` (set by `+`, `-` or the wheel) |

Fit/Fill are recomputed from the area every time it is queried, so resizing the
window changes them automatically. Auto-fit is Fit capped at `1/1`: the whole
media is always visible, and one smaller than the area keeps its own pixels. It
is reached only through the `default-zoom` config - `test_transform_set_mode()` does
not accept it and `transform_cycle_mode()` walks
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

`transform_note_media(t, w, h, paint_limit)` sets the largest displayed side the
handler showing the media can produce: `DISPLAY_LIMIT` for a handler sampling
resident pixels, its rasterizer's range for one that rasterizes on demand (svg:
`SVG_RASTERIZER_RANGE`, 1<<20, because nanosvg's fixed point counts 1024ths of a
device pixel in an `int`).

`rational_less()` compares two ratios exactly without ever widening: equal
integer parts are stripped and the proper remainders are compared inverted, which
makes both denominators smaller at every step.

## Limits on zoom

- **Minimum**: with `pan-beyond-edges` off, the media may not shrink below Fit.
  With it on, the shortest side may shrink to exactly one pixel:
  `1 / (2 * min(media_w, media_h))` - at that ratio `round(shorter * 1/(2*shorter))`
  is 1, and one step further would round to 0.
- **Maximum**: the longer displayed side is the media's paint limit.

A zoom step that clamps to the value it already had leaves the mode untouched:
zooming out at Fit with clamping on stays `ZOOM_FIT`, not `ZOOM_CUSTOM`.

## Rectangle

```
origin = (area_w/2 + pan_x - dw/2,  area_h/2 + pan_y - dh/2)
rect   = [origin, origin + (dw, dh))
```

With `pan-beyond-edges` false the media rect never leaves the media area: the
origin is clamped to `[min(0, area_w - dw), max(0, area_w - dw)]` (likewise for
y), so a media bigger than the area always covers it and a smaller one stays
inside it. The pan is clamped wherever it changes - a key press, a drag, a zoom
step, a resize - so a press in the opposite direction moves the media at once.
Bars at the sides are still display background when Fit does not fill the area.
With the flag true the media may be dragged entirely out of view, and then nothing
is drawn. The origin is then pinned to the range an `int` can hold
(`[INT_MIN, INT_MAX - dw]`) so the reported rect stays well formed; the media is
simply off screen.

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
- **Pan delta** is `round(displayed_size * zoom-step)` per axis, minimum 1 pixel
  and capped at `INT_MAX`, so a pan moves the same *fraction* of the media at
  every zoom. Each key moves
  one axis only. WASD steers the *view*: `A` looks further left, which slides the
  media right. With `pan-invert` the sign of the delta is reversed, so `A` slides
  the media left. A drag instead moves the media with the pointer; the press takes mouse capture, so
it keeps working while the pointer is outside the window.

`transform_reset(t)` runs when a *different* file becomes the item: it restores the
configured default zoom and clears the pan. A preview promoted to the full media
keeps its view, as does a resize.

`transform_copy(dst, src)` transfers the zoom rule, the zoom, the pan and the media
and area sizes they were computed from to another view, so a media object rebuilt
for a file already on screen displays it exactly as its predecessor did.

## Tests

T6.1 Fit/Fill are exact rationals · T6.2 100% is pixel-for-pixel · T6.3 two 15%
steps are 529/400 and come back to 1/1 · T6.4 wheel zoom keeps the cursor's media
pixel under the cursor · T6.5 Fit/Fill recompute on resize · T6.6 100% keeps the
media's relative centre on resize · T6.7 pan clamping with and without
`pan-beyond-edges` · T6.13 Fit leaves display-background bars · T6.14 zoom-out
clamps at Fit · T6.15 the zoom floor renders one pixel · T6.16 the rails survive
40 doublings · T6.17 the pan step follows the zoom · T6.19 the WASD keys pan the
view in the direction of the key · T6.23 several wheel notches in one message are
that many zoom steps · T6.28 a clamped drag stops at the area edge · T6.29 an
anchored zoom keeps the media inside the area · T6.30 the pan step stays a positive
`int` at the largest zoom · T6.31 the zoom percentage is exact and capped at
`INT_MAX` · T6.34 a zoom factor is multiplied in exactly, not as a step · T6.40
auto-fit shows a media whole and never upscales it · T6.42 two views created by
the caller keep separate zoom, pan and mode.
