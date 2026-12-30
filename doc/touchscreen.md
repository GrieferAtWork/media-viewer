# Touchscreen pan and zoom

Fingers on a touchscreen move and scale the view directly: one finger drags it,
two fingers drag and pinch it. Contacts arrive as window messages, one per
pointer; the folding of a frame into the view is the shared gesture module
`src/app/gesture.c` (`Gesture`, declared in `gesture.h`), which the touchpad
session uses too (`doc/touchpad.md`). The per-window contact bookkeeping lives in
`src/app/touchscreen.c`; the object is `TouchScreen` (`touchscreen.h`), owned by
the window whose pointer messages it reads and reached with
`window_touchscreen(win)`.

## The messages

`window_proc` takes `WM_POINTERDOWN`, `WM_POINTERUPDATE`, `WM_POINTERUP` and
`WM_POINTERLEAVE` and passes them to `touchscreen_handle_pointer(screen, message,
wp, lp)`, and consumes them: the system's mouse emulation of a touch does not
reach the window itself. A contact that sits on a child window - a control-bar
button, the media pane - arrives at that child's own procedure instead, where the
system does emulate it as mouse input, so a tap there clicks the control. No
registration is needed: the pointer messages of a digitizer reach the window the
contact sits on.

A message comes from a finger when

- `GetPointerType(GET_POINTERID_WPARAM(wp), &type)` reports `PT_TOUCH`. A mouse or
  a pen that also sends pointer messages is skipped; in self-test mode the posted
  messages have no device behind them and stand for touch.
- `WM_POINTERDOWN`/`WM_POINTERUPDATE` carry `IS_POINTER_INCONTACT_WPARAM(wp)`: a
  hovering pointer is not a finger. `WM_POINTERUP` and `WM_POINTERLEAVE` do not
  carry that flag - they are the message that ends the contact.

The message's `lParam` is the contact's physical screen position: `GET_X_LPARAM`
and `GET_Y_LPARAM` give the point, `app_ScreenToClient` turns it into client
pixels, and `x * MP_PER_PIXEL` stores it in thousandths of a pixel.

## Contacts

`_contacts` holds every pointer currently down, keyed by its pointer id, growing
by doubling (started at 4). `WM_POINTERDOWN`/`WM_POINTERUPDATE` set the position
of that id, `WM_POINTERUP`/`WM_POINTERLEAVE` remove it (the last entry moves into
its slot). After every message the whole list is folded into the gesture: one
contact pans, two pan and pinch, any other number moves nothing.

## The gesture (`gesture.c`)

`gesture_apply(gesture, contacts, count, anchored, anchor_x, anchor_y)` compares
each contact with the same id in the previous frame:

- **Pan**: the deltas of the down contacts are summed and divided by
  `count * MP_PER_PIXEL`; whole pixels go to
  `transform_pan(media_view(render_media(window_render(win))), dx, dy)` and the
  remainder stays in the accumulator, so motion under a pixel is not lost. The
  fingers drag the view with them: a finger moving right pans right.
- **Pinch** (exactly two contacts, both known): `new_distance / old_distance`,
  rounded to millionths, applied with
  `transform_zoom_ratio_about(view, anchor_x, anchor_y, factor, 1000000)`. Spreading
  zooms in, pinching zooms out. The anchor is the midpoint of the two contacts; the
  distances are `hypot` of the thousandths, so they are not rounded to whole
  pixels.

`gesture_note_contacts` records a frame that moves nothing (the touchpad uses it
while the pointer is elsewhere), and `gesture_active()` reports two contacts down -
the state that suppresses the wheel (`input_handle_mouse_wheel`).

**Pan navigation**: a gesture carries the device it came from (`Gesture._device`,
set by `gesture_init`) and keeps the steps of its own pan in its speed ring. When
contacts are down and that device's gate is on (`pan-navigate-touchscreen` here),
`pannav_pan_open` holds the pan; when the last contact lifts, `pannav_pan_end` closes
it with the motion the ring built up and may navigate. The x the view moved by goes
into the ring, and the frame that ends the pan carries the motion the contacts still
made. doc/pannav.md.

**Repaint**: a frame that changed the view marks it dirty, and `ui_invalidate()`
runs only when the queue holds no further `WM_INPUT` or `WM_POINTERUPDATE` …
`WM_POINTERUP`: a burst of contacts moves the view many times and paints once.

No `touchscreen` config key exists: the messages only arrive when a digitizer
does.

## Taps

`_downs` keeps, per contact, the point it came down on. When a contact lifts and
it is the only one down, it is a **tap** if it never moved more than
`TAP_SLACK_PIXELS` (4) from that point; a contact that travelled is a drag and
taps nothing. The lift calls `input_handle_touch_tap(window, x, y, paired)`,
which runs the `tap` gesture (`GEST_TAP`) at that client point.

A tap is the second of a pair when it lands inside the system's double-click
rectangle around the previous one - `GetSystemMetricsForDpi(SM_CXDOUBLECLK /
SM_CYDOUBLECLK, window_dpi(...))` halved - and no more than `GetDoubleClickTime()`
milliseconds have passed; then the `double_tap` gesture (`GEST_DOUBLE_TAP`) runs
on top of the tap gesture, the way a mouse double-click runs its click gesture
too. `_tap_x`, `_tap_y` and `_tap_tick` hold the last tap.

Tap bindings are written like mouse ones: `tap_on_display`,
`double_tap_on_split_divider`, `tap_on_display_left_quarter`,
`double_tap_on_display_center_half`, `tap_anywhere` (doc/config.md). A tap whose
area has no runnable binding coalesces to the area above it.

## Self-tests

Pointer messages are **sent** to a window with
`MAKEWPARAM(id, POINTER_MESSAGE_FLAG_INCONTACT | POINTER_MESSAGE_FLAG_FIRSTBUTTON)`
and a screen position obtained with `app_ClientToScreen`; `test_input_pump`
dispatches them. `test_gesture_hold_packets(gesture, n)` names `n` packets of a
burst as still owed, which is how a test keeps a repaint from flushing when it
cannot leave a message in a queue. `test_touch_contact_count` reads the contacts down,
`test_touchscreen_reset` clears the screen. T43.1 - T43.9 fold sent contacts
directly, T43.12 - T43.17 the tap and double-tap gestures through the binding
table, T43.10 sends messages to the media pane's own window and checks the
forwarding (`doc/gpu.md`).
