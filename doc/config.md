# Configuration (`src/app/config.c`)

One key table is the source of truth: default, kind, storage in `Config`, valid
range. Parsing, UI setters and serialisation share one validate-and-store path.

Colours, sizes and fonts reach the UI through `config()`. A setter takes effect on
the next `ui_invalidate()`; the window is not recreated.

## Locking

One SRW lock guards the config: `config_wlock()`/`config_wunlock()` take it
exclusively, `config_rlock()`/`config_runlock()` in shared mode. Every write
path (`config_set*()`, `config_note_*()`, `test_config_reset()`, `config_load*()`,
`config_save()`) takes it exclusively, so writes are atomic and `normalize()`
is never observed half-applied; readers may overlap each other but are blocked
while a writer holds it. Entry points marked `[lock]` take it themselves; the
`*_locked` helpers behind them run with it already held. Neither mode is
re-entrant, so a locked entry point never calls another entry point.

`config()` returns a pointer to the shared struct. Only the UI thread sets
values, so UI code reads it without the lock. Loader threads never write but
must hold `config_rlock()` around a read and copy any string they need while
holding it — setters free and replace heap strings. Table data (key names,
defaults) needs no lock.

## File

The file beside the exe named after it (`heap_module_sidecar("ini")`: the exe's
own stem plus `.ini`), unless `test_config_set_path()` overrides it — passing `NULL`
restores the exe-derived default. Self-tests use `build\selftest\config.ini`.
Written only when dirty: `config_save()` writes once and clears the flag. The GUI
saves at exit.

## Syntax

```
key = value          # or ; comment; blank lines ignored
```

- Keys are case-insensitive; surrounding spaces are trimmed; a leading UTF-8 BOM
  is skipped.
- Unknown keys, and lines with no `=` that are not comments, are ignored with a
  warning.
- A line starting with `#` or `;` is a comment. Inside a value, `#` or `;` after
  whitespace starts a comment; glued to the value it is part of it (colours start
  with `#`, `;` separates `view-order-pattern` items).
- An invalid value keeps the previous one and warns. Warnings are heap strings, each
  tagged with the key it is about (NULL for a line the parser cannot attribute to a
  key), and readable only by self-tests (`test_config_warning_count()`,
  `test_config_warning(i)`). `config_warnings_drop(&warnings, key)` removes the ones
  about a key.

| Kind | Accepted | Written as |
|---|---|---|
| bool | `true/false`, `1/0`, `yes/no`, `on/off` | `true` / `false` |
| int | decimal integer | decimal |
| float | decimal float | `%g` |
| colour | `#rrggbb`, `rrggbb`, `#rgb`, any hex case | `#rrggbb` lowercase |
| enum | one of the listed names, case-insensitive | the name |
| bindings | comma-separated trigger list | canonical trigger list |
| string | non-empty text after `=` | as given |
| long string | non-empty text after `=` (multiline in the settings dialog) | as given |
| font | non-empty font face name | as given |

An int that doesn't fit in `int` and an empty string are rejected with a warning.
An enum whose first value is `none` also accepts `false/0/no/off` for `none` and
`true/1/yes/on` for the second value.

## Keys and defaults

| Key | Default | Range | Out of range |
|---|---|---|---|
| `display-background` | `#000000` | colour | reject |
| `bar-background` | `#333333` | colour | reject |
| `text-color` | `#ffffff` | colour | reject |
| `media-background-mode` | `checkerboard` | checkerboard, solid | reject |
| `media-background` | `display-background` | colour or the alias | reject |
| `checker-tile` | 16 | 1..10000 | clamp |
| `window-width` / `window-height` | 800 / 600 | 1..100000 | reject |
| `bar-position` | `bottom` | top, left, right, bottom | reject |
| `bar-align` | `start` | start, end | reject |
| `bar-thickness` | 40 | 1..100000 | reject |
| `bar-pad` | 8 | 0..10000 | clamp |
| `button-width` / `button-height` | 90 / 24 | 1..100000 | reject |
| `volume-slider-max-width` | 150 | 1..100000 | reject |
| `font-size` / `ui-font-size` | 14 / 14 | 1..10000 | reject |
| `font` / `ui-font` | `Consolas` / `Segoe UI` | string | — |
| `text-selection-color` | `#6699cc` | colour | reject |
| `text-line-highlight` | `#333333` | colour | reject |
| `text-number-color` / `text-number-background` | `#c0c0c0` / `#333333` | colour | reject |
| `text-whitespace-color` | `#ff8080` | colour | reject |
| `text-caret-alpha` | 200 | 0..255 | clamp |
| `text-caret-blink-ms` | 500 | 0..10000 (0 = steady) | clamp |
| `text-caret-width` | 1 | 1..10 | clamp |
| `text-tab-width` | 4 | 1..1024 | clamp |
| `text-number-pad` | 10 | 0..10000 | clamp |
| `text-whitespace-size` | 1 | 0..10 | clamp |
| `control-bar-visibility` | `always` | never, video+animation, always | reject |
| `fullscreen-bar-visibility` | `never` | never, video+animation, always | reject |
| `time-label-mode` | `current` | current, remaining | reject |
| `default-zoom-image` | `auto-fit` | fit, fill, 100, auto-fit | reject |
| `default-zoom-animation` | `auto-fit` | fit, fill, 100, auto-fit | reject |
| `default-zoom-video` | `fit` | fit, fill, 100, auto-fit | reject |
| `zoom-step` | 0.1 | 0.01..10 | clamp |
| `middle-zoom-step` | 0.004 | 0.0001..10 | clamp |
| `seek-step-seconds` | 10 | 0..3600 | clamp |
| `autoplay` | true | bool | reject |
| `view-order-pattern` | \[...\] (every canonical file extension) | wildcard list | reject |
| `view-order-explorer` | true | bool | reject |
| `view-order-fallback` | `modified-desc` | none, alpha-asc, alpha-desc, version-asc, version-desc, created-asc, created-desc, modified-asc, modified-desc, size-asc, size-desc | reject |
| `menu-items` | the built-in layout (see "Right-click menu") | menu layout | reject |
| `split-layout` | `left-right` | left-right, right-left, top-bottom, bottom-top, none | reject |
| `split-text-pattern` | `*.txt;*.md` | wildcard list | reject |
| `split-separator` | 0.5 | 0.0..1.0 | clamp |
| `split-separator-limit` | 0.1 | 0.0..0.5 | clamp |
| `split-separator-auto-limit` | 0.2 | 0.0..0.5 | clamp |
| `watch-changes` | true | bool | reject |
| `preserve-access-time` | true | bool | reject |
| `remember-position` | true | bool | reject |
| `window-title` | `basename` | basename, full-path, fixed | reject |
| `remember-video-position` | true | bool | reject |
| `remember-text-position` | true | bool | reject |
| `remember-layer-visibility` | true | bool | reject |
| `window-x` / `window-y` | -1 (none) | int | — |
| `window-maximized` | false | bool | reject |
| `upscale-image` / `upscale-animation` / `upscale-video` | `nearest` | nearest, linear | reject |
| `downscale-image` | `linear` | nearest, linear | reject |
| `downscale-animation` / `downscale-video` | `nearest` | nearest, linear | reject |
| `video-decode-ahead` | 250 | 10..60000 (ms) | clamp |
| `video-hardware-decode` | `auto` | none, auto, cuvid, qsv, amf, cuda, d3d11va, dxva2 | reject |
| `image-gpu-rendering` / `animation-gpu-rendering` | `none` | none, d3d11 | reject |
| `video-gpu-rendering` | `d3d11` | none, d3d11 | reject |
| `loop-vieworder` / `loop-videos` / `loop-animations` | true | bool | reject |
| `pan-beyond-edges` | `never` | always, bounded, never | reject |
| `pan-invert` | false | bool | reject |
| `pan-navigate-touchscreen` / `pan-navigate-touchpad` | true | bool | reject |
| `pan-navigate-mouse` | false | bool | reject |
| `pan-coast-touchscreen` / `pan-coast-mouse` / `pan-coast-touchpad` | true | bool | reject |
| `pan-navigate-speed-weight` | 8 | 0.0..100.0 | clamp |
| `pan-navigate-speed-window-ms` | 500 | 1..10000 (ms) | clamp |
| `pan-coast-inertia-divisor` | 1.5 | 1.0..100.0 | clamp |
| `pan-coast-inertia-ms` | 16 | 1..10000 (ms) | clamp |
| `preload-prev-count` / `preload-next-count` | 0 / 1 | 0..64 | clamp |
| `preload-threads` | 2 | 0 or more | clamp |
| `stream-animations` | true | bool | reject |
| `shell-thumbnail-cache` | true | bool | reject |
| `loader-thread-worker-timeout-ms` | 30000 | 1..3600000 | clamp |
| `loading-overlay-ms` | 10 | 0..60000 (ms) | clamp |
| `reopen-after-restart` | true | bool | reject |
| `touchpad-enabled` | true | bool | reject |
| `touchpad-scale-x` / `touchpad-scale-y` | 1500 / 1500 | 0.0..100000.0 | clamp |
| `bind-*` (35 keys) | see "Bindings" | trigger lists | reject |

Sizes are logical (96 dpi) pixels; `dpi_scale()` converts them at use time.
The text pane's number pad and caret width are the exception: Scintilla takes
them as pane pixels (`doc/textview.md`).
Touchpad scales are the exception: they are DPI-adjusted screen pixels that a full
side-to-side pad sweep pans (`touchpad_motion.c` multiplies by `dpi / 96`).

Behaviour details live in the consuming module: `control-bar-visibility` and
`fullscreen-bar-visibility` in `ui_bar.c` — the first applies outside fullscreen, the
second inside it; `video+animation` shows the bar only for animated media, but always
before any media is loaded — `doc/rendering.md`; `bar-position` puts the band on a
client edge and `bar-thickness` measures it across that edge, `bar-align` decides which
end of the band the controls fill from and, for sliders, which end reads as zero —
`ui_bar_band_rect`, `test_ui_bar_is_vertical`; `window-title` picks the title-bar
text in `render.c`: the basename of the item on the pipeline (`basename`, the default),
its whole path (`full-path`), or the app name `Media Viewer` whatever is on screen
(`fixed`); with no item the first two show the message the empty display area carries —
`config_window_title(cfg, path)`; `time-label-mode` decides what the
label beside the seek bar shows before the slash — the position reached (`current`) or,
with a leading `-`, what the run still has (`remaining`);
`volume-slider-max-width` caps how wide the volume track bar gets in the band (it is
absent entirely when the media on screen has no audio); `default-zoom-image` /
`default-zoom-animation` / `default-zoom-video` pick the zoom rule a media item's
view starts with — `config_default_zoom(kind, animated)` maps a media to one of them
(video, a media with more than one frame, everything else) and `transform_reset()`
applies it (`auto-fit` = Fit capped at 1/1, unreachable by the zoom cycle —
`doc/transform.md`); `pan-invert` in `input.c` (keys move the media
instead of steering the view; drags and pad gestures unaffected); `pan-navigate-touchscreen` /
`pan-navigate-mouse` / `pan-navigate-touchpad` in `pannav.c` (which devices preview a
neighbour while panning and step onto it when the pan ends — `doc/pannav.md`);
`pan-coast-touchscreen` / `pan-coast-mouse` / `pan-coast-touchpad` in `pannav.c` (which
devices let a pan leave the media coasting, whatever their navigation gate says);
`pan-navigate-speed-weight` and `pan-navigate-speed-window-ms` in `pannav.c` (how much the
speed a pan ends with counts toward the step onto the neighbour, and how far back in time
the pan's steps count for it); `pan-coast-inertia-divisor` and `pan-coast-inertia-ms` in `pannav.c` (how much
the speed a pan that stepped nowhere is left with is divided by, and over how many
milliseconds that division is measured — `doc/pannav.md`); `middle-zoom-step`
in `input.c` (the fraction of the zoom each screen pixel of pointer travel adds while
the middle button is held on the media — `doc/rendering.md`);
`seek-step-seconds` in `input.c` (the size of a seek jump: a video is seeked by
that many milliseconds, an animation lands on the frame covering that time, and a
jump past either end of the run stops at that end);
`reopen-after-restart` at session end (`WM_QUERYENDSESSION` writes the session file
holding the view order and the window geometry; the restart was registered at app
start — `doc/session.md`); `shell-thumbnail-cache` in `thumbcache.c` (a loader thread
asks the shell's thumbnail cache for a stored picture of the file before decoding
it; the lookup is skipped in self-test mode — `doc/thumbcache.md`);
`preserve-access-time` in `util.c`: the handle `file_open_read` gives a media file
is marked with the all-set last-access sentinel immediately after the open, so
reads through it (the header sniff and the decode that follows) leave the file's
last-access time untouched. FFmpeg opens video files on its own, so a video's
last-access time is not held; `view-order-explorer` decides in `vieworder.c`
whether a view order is read from an Explorer view at all, and
`view-order-fallback` picks the sort `vieworder_fallback.c` applies to the folder
of the launched file when there is no Explorer order (`doc/vieworder.md`).

## Wildcard lists

`view-order-pattern` and `split-text-pattern` are `;`-separated wildcards matched
against the basename, case-insensitively: `*` = any run, `?` = exactly one.
Whitespace around items is ignored; an empty value is rejected. Matcher:
`name_matches_patterns()` in `src/app/util.c`.

`view-order-pattern` filters only the media view-order — nothing else filters a
file, and an opened file is displayed whatever its name. `split-text-pattern`
decides which neighbour counts as a media file's description (`doc/split.md`).

## Right-click menu

`menu-items` is the whole layout of the context menu: a comma-separated list of
items, in the order they appear (`src/app/menu_layout.c`). Each item is one of:

| Item | Means |
|---|---|
| `command-name` | the command's own label and glyph |
| `icon-id."label"` | a label-only entry carrying glyph `icon-id` (decimal, `src/app/icon_ids.h`, 1..`ICON_ID_MAX`); clicking it does nothing |
| `"label"` | a label-only entry with no glyph |
| `-` | a separator |

A trailing `?` on a command makes the entry - and its whole sub-menu - disappear
when the current state cannot carry it; without `?` an unusable entry stays,
greyed. `item:{sub-items}` nests a sub-menu, opened on hover; nesting is
unbounded. An entry with a sub-menu is a header: clicking it opens the sub-menu
and runs nothing. A command header is written again as the first item of its own
sub-menu, where it is clickable; a label-only header has no command to write.
The Play / pause header is the exception: its sub-menu lists `play` and `pause`,
each with the glyph of its own action, and `?` leaves out whichever one the play
state cannot take - exactly one of the two is on the menu.
Names are the enum identifiers without `CMD_`, case-insensitive
(`prev`, `zoom_fit`, `close`); `close_app` is an alias of `close`. Every
`CMD_*` has a name and a label, so any command can be listed. An unparseable
value is rejected and the previous layout is kept, with a warning.

The default: `play_pause?:{play?, pause?, seek_back, seek_forward, prev_frame,
next_frame}, volume_mute?:{volume_mute, volume_up, volume_down}, prev, next,
enter_fullscreen?, exit_fullscreen?, zoom_cycle:{zoom_cycle, zoom_in, zoom_out,
-, zoom_auto, zoom_fit, zoom_fill, zoom_hundred}, 36."Pan":{pan_left, pan_right,
pan_up, pan_down}, layers?, -, show_in_explorer, open_externally, copy_filename,
copy_reference, -, reload, rename, move_to_trash, -, settings, close`.

`layers` is the one entry whose sub-menu is not written in the layout: it is built
from the media on screen, one entry per layer (`doc/rendering.md`), and `?` hides
it when the media has no layers.

## Bindings

Each command has one `bind-<name>` key: a comma-separated trigger list. A press
runs **every** command with a matching trigger. `MAX_BINDINGS_PER_COMMAND` (8)
caps a list; duplicates count once. An unparseable trigger rejects the whole value
and warns.

| Trigger | Written as |
|---|---|
| key | modifiers `ctrl`/`control`, `shift`, `alt`/`menu` joined by `+`, then exactly one key: a name (`left`, `f11`, `plus`, `media_next`), a single letter/digit, or a character (`,`, `.`, `+`) |
| mouse or touch gesture | `left_click`, `right_click`, `middle_click`, `double_click`, `mouse_back`, `mouse_forward`, `tap`, `double_tap`, with optional suffix `_anywhere` (default), `_on_display`, `_on_display_left_quarter`, `_on_display_right_quarter`, `_on_display_center_half` or `_on_split_divider` |
| none | `none` or empty |

Key names: arrows, `home`, `end`, `pageup`, `pagedown`, `esc`/`escape`, `space`,
`enter`, `tab`, `backspace`, `insert`, `delete`, `printscreen`, `numlock`,
`scrolllock`, `capslock`, `plus`, `minus`, `comma`, `period`, `semicolon`,
`slash`, `grave`, `backslash`, `quote`, `oem8`, `f1`–`f24`, `numpad0`–`numpad9` and
the numpad operators, `media_play_pause`/`media_next`/`media_prev`/`media_stop`,
`volume_mute`/`volume_down`/`volume_up`, the `browser_*` keys, `apps`.
`play_pause`, `media_previous` and `mute` are aliases.

A key trigger matches only with exactly its modifiers (`w` doesn't fire while Ctrl
is held). `_on_display` limits a gesture to clicks above the control-bar band
(`ui_bar_band_top`) and not on the split separator; `_on_display_left_quarter` /
`_on_display_right_quarter` limit it to the first or last quarter of that display
area; `_on_display_center_half` limits it to the middle half, the part the two
quarters leave over; `_on_split_divider` limits it to the pointer being within grab
distance of that separator (`doc/split.md`).

Areas form a ladder, specific to general (`_on_display_left_quarter` → `_on_display`
→ no suffix). A gesture runs every command bound to the most specific area it lands
in **whose command can run right now**; when none of them can (unbound, or a state
that makes it impossible — Prev with no neighbour, zoom with nothing on screen), the
gesture coalesces to the area above it, and so on up to `_anywhere`.
Binding a gesture takes over its default behaviour — a bound
`right_click` no longer opens the context menu. The `apps` key opens the context
menu as well, at the pointer when it is inside the client area and at its centre
otherwise; unbinding `bind-open-menu` leaves the key with no effect. The mouse
wheel is not a binding: it always zooms about the cursor.

| Key | Default triggers | Command |
|---|---|---|
| `bind-prev` / `bind-next` | `mouse_back, left, media_prev, tap_on_display_left_quarter` / `mouse_forward, right, media_next, tap_on_display_right_quarter` | prev / next media |
| `bind-play-pause` | `space, k, left_click_on_display, tap_on_display, media_play_pause` | play/pause |
| `bind-prev-frame` / `bind-next-frame` | `comma` / `period` | step one frame, pausing playback |
| `bind-seek-back` / `bind-seek-forward` | `j` / `l` | jump `seek-step-seconds` along the run |
| `bind-fullscreen` | `f11, f, double_click_on_display, double_tap_on_display_center_half` | toggle fullscreen |
| `bind-exit-fullscreen` | `esc` | leave fullscreen |
| `bind-close-layer-menu` | `esc` | bring the layer list down |
| `bind-zoom-cycle` / `bind-zoom-in` / `bind-zoom-out` | `o` / `plus` / `minus` | zoom |
| `bind-pan-up` / `bind-pan-down` / `bind-pan-left` / `bind-pan-right` | `w` / `s` / `a` / `d` | pan |
| `bind-auto-separator` | `double_click_on_split_divider, double_tap_on_split_divider` | place the split separator at the media's aspect ratio |
| `bind-reset-layers` | `none` | put every layer of a layered picture back to the visibility the file gives |
| `bind-volume-up` / `bind-volume-down` / `bind-mute` | `volume_up` / `volume_down` / `m, volume_mute` | volume |
| `bind-rename` / `bind-explorer` / `bind-copy-filename` / `bind-copy-reference` / `bind-move-to-trash` | `f2` / `u` / `ctrl+c` / `ctrl+shift+c` / `delete` | file actions |
| `bind-open-externally` / `bind-reload` / `bind-settings` / `bind-close-app` / `bind-about` | `e` / `f5, ctrl+r` / `ctrl+p` / `ctrl+w` / `f1` | open / reload / settings / quit / About |
| `bind-rename-confirm` / `bind-rename-cancel` / `bind-settings-close` | `none` | dialog buttons |
| `bind-open-menu` | `apps` | the context menu, at the pointer |

## Key table metadata

`config_keys.c` holds the table: `name`, `label`, `kind`, `def`, the offset into
`Config`, the range, the enum names, the binding slot, and the settings-dialog
`tab`, `section` and `sub`. `config_key_table()` gives the array,
`config_key_count()` its length, `config_find_key(name)` one entry. A key with no
`tab` belongs only to the "All settings" page. Table data is read-only and needs
no lock.

## Staging

The settings dialog edits a copy rather than the live model:

- `config_snapshot(&stage)` deep-copies the live config; the copy owns its heap
  strings and is released with `config_snapshot_free()`.
- `config_stage_set(&stage, key, text, &warnings)` runs the same validation and
  normalisation as a live setter, on the copy.
- `config_apply(&stage)` commits every key of the copy into the live config and
  returns whether anything changed; a committed value sets the dirty flag, so the
  next `config_save()` (the one on app exit) writes it.

Window geometry is never taken from a stage: `window.c` records the placement of
the live window, and the dialog re-writes those keys from the live model before
committing, unless the user changed them in the dialog.

## Derived rules

`normalize()` runs after a full `.ini` load and after every accepted setter value:

- `media-background` set to the literal `display-background` records an alias: the
  media colour tracks the display background and is written back as the alias.
- `remember-position = false` clears `window-x`/`window-y` to -1 and
  `window-maximized` to false.

## Window geometry

`window.c` handles `WM_MOVE`/`WM_SIZE` and calls `config_note_window_placement()` /
`config_note_window_size()`, storing the origin and the show state when remembering
is enabled. The origin is `WINDOWPLACEMENT.rcNormalPosition` — the restored
rectangle — so a maximized, snapped (`IsWindowArranged`) or minimized window never
writes the rectangle it borrows from the monitor. Minimizing is remembered as the
restored state. `window-width`/`window-height` (logical px) are recorded only while
the window is restored: a maximized or snapped client area is the monitor's, and a
minimized window has none to measure. Fullscreen geometry belongs to the monitor and
is not recorded at all.

`window-x`, `window-y` and `window-maximized` are written only when a placement was
actually remembered (`config_window_placement_known()`), so a genuine `-1` isn't
confused with "none". `window_create()` uses the remembered origin or
`CW_USEDEFAULT`, and shows the window with `SW_SHOWMAXIMIZED` when the remembered
show state says maximized. These keys are read once at creation: changing them later
does not move or resize a live window.

At a session end `config_save_at_session_end()` skips the write entirely when only
the geometry changed (`config_is_window_geometry_key()` covers `window-x`,
`window-y`, `window-maximized`, `window-width`, `window-height`); when anything else
changed, the write carries the geometry the model read from the file, not the live
one. `test_config_dirty_window_only()` reports whether every pending change is
geometry. The live geometry of a session goes to the session file (`doc/session.md`).

## Serialisation

`test_config_serialize()` emits the canonical text (keys in table order, canonical value
spelling) as a heap string the caller frees. `test_config_value_text()` returns the
canonical text of one key, also heap-allocated and caller-freed.
