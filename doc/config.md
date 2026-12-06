# Configuration (`src/app/config.c`)

One table of keys is the single source of truth: it holds the documented default,
the value kind, where the value lives in `Config`, and its valid range. Defaults,
`.ini` parsing, UI setters and serialisation all go through the same
validate-and-store path, so a value cannot be valid in one place and invalid in
another.

Colours, sizes and fonts reach the UI through `config()`. Appearance values that
have no key yet are literals in the module that uses them - the text pane's
selection, caret, line-number and whitespace colours, for instance
(`doc/textview.md`). A setter takes effect on the next `ui_invalidate()`; the
window is not recreated.

## Locking

One critical section guards the config. Every write path (`config_set*()`,
`config_note_*()`, `config_reset()`, `config_load*()`, `config_save()`) takes it,
directly or through `config_set_int()`, so a write is atomic and the derived rules
in `normalize()` can never be observed half-applied. Entry points that take the
lock themselves are marked `[lock]` in `src/app/config.h` and `src/app/config.c`;
the ones without the mark either read only the static key table or expect the
caller to hold the lock.

`config()` returns a pointer to the shared struct. Only the UI/main thread ever
calls a setter, so UI code reads `config()` directly, without the lock. The image
loader and the media view-order loader threads never write: they must briefly hold
`config_lock()` / `config_unlock()` around a `config()` read, and copy any string
they need while holding it — a setter frees and replaces the heap strings. Key
names and defaults are static table data and need no lock. Critical sections are
re-entrant, so a setter may be called while the same thread already holds the lock.

## File

- Path: `media-viewer.ini` next to the executable (`heap_module_dir()`), unless
  `config_set_path()` overrides it. Self-tests point it at
  `build\selftest\config.ini`.
- Written only when the config is dirty: `config_save()` writes once and clears
  the flag; calling it again with no change writes nothing. The GUI saves at exit.

## Syntax

```
key = value          # or ; comment; blank lines ignored
```

- Keys are case-insensitive; surrounding spaces are trimmed.
- Unknown keys are ignored and recorded as warnings.
- A line starting with `#` or `;` is a comment, even if it contains `=`. Inside
  a value, a `#` or `;` that follows whitespace starts a comment; one glued to
  the value is part of it (a colour value starts with `#`, and `;` separates the
  items of `view-order-pattern`).
- A line with no `=` (and not a comment) is warned about and ignored.
- A leading UTF-8 BOM is skipped.
- An invalid value keeps the previous value and records a warning. Warnings are
  heap strings, queryable with `test_config_warning_count()` / `test_config_warning(i)`.
  Nothing in the GUI surfaces them: only the self-tests read them.

Value formats:

| Kind | Accepted | Written as |
|---|---|---|
| bool | `true/false`, `1/0`, `yes/no`, `on/off` | `true` / `false` |
| int | decimal integer | decimal |
| float | decimal float | `%g` |
| colour | `#rrggbb`, `rrggbb`, `#rgb` (any hex case) | `#rrggbb` lowercase |
| enum | one of the listed names, case-insensitive | the name |
| bindings | comma-separated trigger list, see "Bindings" | canonical trigger list |
| string | non-empty text after `=` | as given |

An int that does not fit in `C int` and an empty string value are both rejected
with a warning.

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
| `bar-height` | 40 | 1..100000 | reject |
| `bar-pad` | 8 | 0..10000 | clamp |
| `button-width` / `button-height` | 90 / 24 | 1..100000 | reject |
| `font-size` / `ui-font-size` | 20 / 14 | 1..10000 | reject |
| `font` / `ui-font` | `Consolas` / `Segoe UI` | string | — |
| `fullscreen-hides-bar` | true | bool | reject |
| `control-bar-visibility` | `video+animation` | never, video+animation, always | reject |
| `default-zoom` | `auto-fit` | fit, fill, 100, auto-fit | reject |
| `zoom-step` | 0.1 | 0.01..10 | clamp |
| `autoplay` | true | bool | reject |
| `view-order-pattern` | `*.bmp;*.jpg;*.jpeg;*.png;*.apng;*.gif;*.svg;*.psd;*.tga;*.ppm;*.pgm;*.ico;*.txt;*.md;*.mp4;*.mov;*.mkv;*.avi;*.flv` | wildcard list, see below | reject |
| `split-layout` | `left-right` | left-right, right-left, top-bottom, bottom-top, none | reject |
| `split-text-pattern` | `*.txt;*.md` | wildcard list, `;`-separated | reject |
| `split-separator` | 0.5 | 0.0..1.0 | clamp |
| `watch-changes` | true | bool | reject |
| `remember-position` | true | bool | reject |
| `window-x` / `window-y` | -1 (none) | int | — |
| `upscale-image` / `upscale-animation` / `upscale-video` | `nearest` | nearest, linear | reject |
| `downscale-image` | `linear` | nearest, linear | reject |
| `downscale-animation` / `downscale-video` | `nearest` | nearest, linear | reject |
| `loop-vieworder` / `loop-videos` / `loop-animations` | true | bool | reject |
| `pan-beyond-edges` | true | bool | reject |
| `pan-invert` | false | bool | reject |
| `preload-prev` / `preload-next` | false / true | bool | reject |
| `stream-animations` | true | bool | reject |
| `loader-thread-worker-timeout-ms` | 30000 | 1..3600000 | clamp |
| `reopen-after-restart` | true | bool | reject |
| `touchpad-enabled` | true | bool | reject |
| `touchpad-scale-x` / `touchpad-scale-y` | 1500 / 1500 | 0.0..100000.0 | clamp |
| `bind-*` (29 keys, listed under "Bindings") | see below | trigger lists | reject |

Sizes are logical (96 dpi) pixels; `dpi_scale()` converts them at use time.
`touchpad-scale-x`/`touchpad-scale-y` are the exception: they are DPI-adjusted
screen pixels a full side-to-side sweep of the touchpad pans
(`touchpad_motion.c` multiplies by `dpi / 96` directly).

`control-bar-visibility` is applied by `ui_bar.c`: `never` hides the bar,
`always` shows it, and the default `video+animation` shows it only for animated
media — until any media is loaded at all, when the bar is the window shell. See
`doc/rendering.md`.

`default-zoom` is read by `transform_reset()`; `auto-fit` means Fit capped at
`1/1` and has no UI route — the zoom cycle never reaches it. See `doc/transform.md`.

`pan-invert` is applied by the pan commands in `input.c`: with it on, each of
`W`/`A`/`S`/`D` (and the matching menu entries) moves the media the way the key
names instead of steering the view. Drags and pad gestures are unaffected.

`reopen-after-restart` is read when the session ends: with it on, `WM_QUERYENDSESSION`
writes the view-order to a seed file and registers the process with
`RegisterApplicationRestart`. See `doc/vieworder.md`.

## Wildcard lists

`view-order-pattern` and `split-text-pattern` are both `;`-separated lists of
wildcards matched against the file name (the basename, not the path): `*` stands
for any run of characters, `?` for exactly one, and the comparison is
case-insensitive. Whitespace around an item is ignored. The matcher is
`name_matches_patterns()` in `src/app/util.c`. An empty value is rejected like any
other empty string.

`view-order-pattern` filters the media view-order only (`doc/vieworder.md`);
nothing else filters a file, and a file that is opened is displayed whatever its
name. `split-text-pattern` decides which neighbour of a media file counts as its
description (`doc/split.md`).

## Bindings

Every command has one `bind-<name>` key: a comma-separated list of triggers. A
press or gesture runs **every** command that has a matching trigger, so one
command can answer several triggers and one trigger can drive several commands.
`MAX_BINDINGS_PER_COMMAND` (8) caps a list; duplicates inside it are counted once.
A trigger that cannot be parsed rejects the whole value and warns.

| Trigger | Written as |
|---|---|
| key | modifiers `ctrl`/`control`, `shift`, `alt`/`menu` joined by `+`, then exactly one key: a name (`left`, `f11`, `plus`, `media_next`), a single letter/digit, or a character (`,`, `.`, `+`) |
| mouse gesture | `left_click`, `right_click`, `middle_click`, `double_click`, `mouse_back`, `mouse_forward`, with the optional suffix `_anywhere` (default) or `_on_media` |
| none | `none` or an empty value — the command has no trigger |

Key names: arrows, `home`, `end`, `pageup`, `pagedown`, `esc`/`escape`, `space`,
`enter`, `tab`, `backspace`, `insert`, `delete`, `printscreen`, `numlock`,
`scrolllock`, `capslock`, `plus`, `minus`, `comma`, `period`, `semicolon`,
`slash`, `grave`, `backslash`, `quote`, `oem8`, `f1`–`f24`, `numpad0`–`numpad9`
and the numpad operators, `media_play_pause`/`media_next`/`media_prev`/`media_stop`,
`volume_mute`/`volume_down`/`volume_up`, the `browser_*` keys, `apps`.
`play_pause`, `media_previous` and `mute` are aliases.

A key trigger matches only with exactly its modifiers: `w` does not fire while
Ctrl is held. A gesture fires wherever the pointer is; `_on_media` limits it to
clicks above the control-bar band (`ui_bar_band_top`). A gesture bound to a
command takes over its default behaviour — a bound `right_click` no longer opens
the context menu.

| Key | Default triggers | Command |
|---|---|---|
| `bind-prev` / `bind-next` | `mouse_back, left, media_prev` / `mouse_forward, right, media_next` | prev / next media |
| `bind-play-pause` | `space, left_click_on_media, media_play_pause` | play/pause |
| `bind-prev-frame` / `bind-next-frame` | `comma` / `period` | step one frame |
| `bind-fullscreen` | `f11, f, double_click_on_media` | toggle fullscreen |
| `bind-exit-fullscreen` | `esc` | leave fullscreen |
| `bind-zoom-cycle` / `bind-zoom-in` / `bind-zoom-out` | `o` / `plus` / `minus` | zoom |
| `bind-pan-up` / `bind-pan-down` / `bind-pan-left` / `bind-pan-right` | `w` / `s` / `a` / `d` | pan |
| `bind-volume-up` / `bind-volume-down` / `bind-mute` | `volume_up` / `volume_down` / `m, volume_mute` | volume |
| `bind-rename` / `bind-explorer` / `bind-copy-filename` / `bind-copy-reference` / `bind-move-to-trash` | `f2` / `l` / `ctrl+c` / `ctrl+shift+c` / `delete` | file actions |
| `bind-open-externally` / `bind-reload` / `bind-settings` / `bind-close-app` | `e` / `f5, ctrl+r` / `ctrl+p` / `ctrl+w` | open / reload / settings / quit |
| `bind-rename-confirm` / `bind-rename-cancel` / `bind-settings-close` | `none` | dialog buttons |

The mouse wheel is not a binding: it always zooms about the cursor, which no
command carries.

## Derived rules

`normalize()` runs once over the whole config — after a `.ini` has been read in
full and after every accepted setter value — so all paths end in the same state:

- `media-background` set to the literal `display-background` records an alias:
  the media colour then tracks the display background and is written back as the
  alias, not as a colour.
- `bar-height` is grown to at least `button-height + 2 * bar-pad`.
- `remember-position = false` clears `window-x`/`window-y` to -1.

## Window geometry

`window.c` handles `WM_MOVE` and `WM_SIZE` and calls `config_note_window_position()`
and `config_note_window_size()`, which store the outer origin and the logical
client size when remembering is enabled. Nothing else is recorded: fullscreen
geometry belongs to the monitor, not to the window.

`window-x`/`window-y` are written only when a position has actually been
remembered (`config_window_position_known()`), so a genuine position of `-1` is
never confused with "no position". `window_create()` uses the remembered origin,
or `CW_USEDEFAULT` when there is none.

These keys are geometry, not UI settings: they are read once in `window_create()`
and changing them through a setter does not move or resize an already-created
window.

## Serialisation

`config_serialize()` emits the canonical text (keys in table order, canonical
value spelling) as a heap string the caller frees. `test_config_value_text()` returns
the canonical text of one key as a heap string the caller frees.
