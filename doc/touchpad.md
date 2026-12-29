# Two-finger touchpad motion

A precision touchpad drives pan and zoom continuously, without steps. The raw HID
reading lives in `src/app/touchpad.c`, the gesture maths in
`src/app/gesture.c` (`Gesture`, declared in `gesture.h` - shared with the
touchscreen, `doc/touchscreen.md`). A gesture session is an object
(`TouchpadMotion`, declared in `touchpad_motion.h`); `touchpad_motion_init(session, window)`
gives it the window it reports to, and it owns the pad it reads (`Touchpad`, declared
in `touchpad.h`, with its hook and per-device state behind an opaque
`TouchpadCtx` pointer). The window whose message loop receives the pad's reports
owns the session and reaches it with `window_touchpad(win)`.

## The hook

The hook follows the mouse pointer: a `WM_MOUSEMOVE` on the window opens it, a
`WM_MOUSELEAVE` closes it, and `window_destroy()` ends the session with the
window. `TrackMouseEvent` with `TME_LEAVE` is armed on every move, so a pointer
that walks out and stops still reports its exit - on the window the pointer is on.
A window whose client area a child covers receives no pointer messages, so while
the media pane is drawn by the device (`doc/gpu.md`) the leave is tracked on the pane: the pane's
leave reaches the window as its own and closes the hook, and a leave the window
reports while the pointer sits on the pane does not. Band buttons and everything
outside the window close it. Arming a window the pointer is not on posts its leave
at once, so a leave never re-arms tracking - only a move does.

The HidP parsing functions are not linked: `hid_require()` (`src/app/dynlib/hid.h`)
`LoadLibrary`s `hid.dll` on the first pad open and resolves `HidP_GetCaps`,
`HidP_GetValueCaps`, `HidP_GetButtonCaps`, `HidP_GetUsageValue` and
`HidP_GetUsages` into a `LibHid` singleton. When the module cannot be bound,
`touchpad_open()` registers nothing and behaves as `touchpad-enabled = false`.

`touchpad_motion_open(session)` registers `HID_USAGE_PAGE_DIGITIZER` /
`HID_USAGE_DIGITIZER_TOUCH_PAD` with `dwFlags = RIDEV_INPUTSINK` and
`hwndTarget = hwnd`, so reports arrive whatever window has the focus;
`touchpad_motion_close(session)` removes the registration with `RIDEV_REMOVE` and
clears frames that were only partly collected. `touchpad_motion_fini(session)`
closes the hook, frees the pad's parsing state and ends the instance. In self-test mode the
open/closed state is tracked but nothing is registered, so the harness never sees
pad reports. Every pad report arrives as `WM_INPUT` and goes to
`touchpad_motion_handle_input(session, raw_input)`; `test_touchpad_hook_is_open(session)`
reports whether that session's pad is registered.

A frame still only moves the view while the pointer is on the window with
nothing stacked above it (`window_pointer_is_over(win)`).

Pad input cannot be injected by the self-tests. `touchpad_motion.c` is exercised
directly with hand-built frames (T7.37–T7.44, T7.66) and the hook state is driven
with posted mouse messages (T7.48).

## Packets and frames (`touchpad.c`)

One `WM_INPUT` is one HID packet, not one frame: a frame can span several packets.
Per device (built on the first packet from that handle) `touchpad.c` keeps:

- the preparse data, its value caps and button caps;
- one contact slot per link collection. A cap for generic X, generic Y or the
  contact identifier (`0x51`) creates the slot and records that cap; a cap for the
  contact count (`0x54`) is stored separately; a button cap for confidence (`0x47`)
  marks an existing slot. Slots without both X and Y are dropped. `max_x`/`max_y`
  are the largest `LogicalMax` of the surviving X and Y caps.
- `inputs`: the frame being assembled, one entry per contact id, kept sorted by id.
  A slot with no contact identifier gets id `0x10000 + slot_index`.

For each packet:

1. If the device has a contact-count cap, read it (seeded with that cap's
   `LogicalMax`). A non-zero count starts a frame: `inputs` is cleared and
   `inputs_expected` is set to it. Without a contact-count cap every packet is its
   own frame with expected count 1.
2. For every slot: read X and Y with `HidP_GetUsageValue` (a slot whose X or Y is
   missing is skipped), then the id, then its digitizer button usages with
   `HidP_GetUsages` — one retry after `HIDP_STATUS_BUFFER_TOO_SMALL` with a bigger
   buffer. The tip switch (`0x42`) and confidence give `pressed`; a slot with no
   confidence cap counts as confident.
3. When `input_count >= inputs_expected`, the complete frame goes to the sink the
   pad was initialised with - for a session that is `touchpad_motion_apply(session,
   count, inputs, max_x, max_y)`.

## Positions (`touchpad_motion.c`)

`touchpad_coord_millipixels(coord, dimension, scale, dpi)` turns pad units into
thousandths of a screen pixel:

```
pixel = coord / dimension * touchpad_scale * dpi / 96
```

`touchpad-scale-x` / `touchpad-scale-y` (default 1500) are the DPI-adjusted screen
pixels a full side-to-side sweep of the pad carries.

## Motion

Each session keeps its own pad and its own `Gesture`; every `touchpad_motion_*`
call works on the session it is given. The pressed contacts of a frame are turned
into `GestureContact` positions in thousandths of a pixel and handed to
`gesture_apply` (or to `gesture_note_contacts` when the pointer is elsewhere).

Each frame is compared with the previous one, per contact id. The history is the
pressed contacts of the previous frame - at most two, since a gesture needs
exactly two fingers. Only a frame with exactly two pressed contacts moves the
view; a frame with any other number of pressed contacts clears the pan accumulator
and does nothing, and the contacts still go into the history (the first two of
them). With both fingers known from the previous frame:

- **Pan**: the average of the two finger deltas. Their sum accumulates in
  thousandths of a pixel; whole pixels go to `transform_pan(media_view(render_media()), dx, dy)` and the
  remainder carries over. The fingers drag the view with them: a finger moving
  right pans right.
- **Zoom**: `new_distance / old_distance` between the two fingers, rounded to
  millionths and applied with `transform_zoom_ratio_about(media_view(render_media()), x, y, factor, 1000000)`.
  Spreading zooms in, pinching zooms out. The anchor is the fingers' midpoint: the
  pad spans the monitor the window is on, so pad units `(mid_x, mid_y)` become
  screen pixels `monitor.left + mid_x / max_x * monitor_width` (likewise for y),
  which `ScreenToClient` turns into client coordinates.

**Pointer**: a frame is folded into the view only while the mouse pointer is on
the window and nothing is stacked above it (`GetCursorPos` + `WindowFromPoint`,
`window_pointer_is_over(win)`). The device is registered as an input sink, so reports reach the app regardless of
focus; only the window under the pointer reacts. A frame arriving with the pointer
elsewhere moves nothing, `touchpad_motion_gesture_active()` reports false, and
the fingers stay in the history so the gesture continues from the next frame
rather than jumping.

**Repaint**: a frame that changes the view marks it dirty and `ui_invalidate()` is
called only when the message queue holds no further pointer packet
(`PeekMessageW` over `WM_INPUT` and `WM_POINTERUPDATE` - `WM_POINTERUP`). A burst
of packets therefore moves the view many times and paints once; a frame that
changes nothing paints nothing.

`touchpad_motion_gesture_active()` is true while the newest frame has exactly two
pressed contacts and the pointer is on the window. `input_handle_mouse_wheel`
returns immediately then, so the wheel neither zooms nor accumulates; it resumes
as soon as a finger lifts or the pointer leaves the window.

**Pan navigation**: the pad's gesture is tagged `PAN_DEVICE_TOUCHPAD`. While exactly
two fingers are down `pannav_note_pan` opens the pan; a frame with fewer than two
calls `pannav_end_pan`, which may step onto the previewed neighbour. The frame that
ends it still reports the motion its fingers made: it is the pan's last step. The
x the view moved is handed to `pannav_note_pan_delta`. The gate is
`pan-navigate-touchpad`. doc/pannav.md.
