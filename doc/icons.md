# Command glyphs and the application icon

Every command with a control carries a glyph embedded in the executable.

## Where they come from

`src/app/res.rc` embeds one ICON group per command, named by the numeric ids of
`src/app/icon_ids.h` (`CMD_ICON_PREV`, `CMD_ICON_ZOOM_IN`, …), each holding 16, 24,
32, 48, 64 and 96 px images. Commands whose action belongs to a dialog that is not on
screen (`CMD_NONE`, `CMD_RENAME_CONFIRM`, `CMD_RENAME_CANCEL`, `CMD_SETTINGS_CLOSE`)
have no glyph and no id. `src/app/icons.c` maps each `Command` to its id, and
`store_image()` asks the system which image of the group best fits the requested size
(`LookupIconIdFromDirectoryEx`) and caches it per id — the resource data is part of
the executable image and is used in place. The cache is sized by `ICON_ID_MAX`.

Cache and scratch surface sit in one process-wide `IconStore`; its `_lock` guards
every field and each entry point takes it itself, so a glyph drawn by one window
on one thread never sees another window's half-blended scratch.

Five ids have no control-bar button: `CMD_ICON_ZOOM_AUTO`, `CMD_ICON_ZOOM_FIT`,
`CMD_ICON_ZOOM_FILL`, `CMD_ICON_ZOOM_HUNDRED` and `CMD_ICON_ZOOM_CUSTOM`. They are the
glyphs of the zoom rules, drawn by the zoom button through
`icon_id_for_zoom_mode(ZoomMode)` (the four special modes) and the custom mark for a
level of its own; the four rule commands carry them in the right-click menu.
`CMD_ICON_ENTER_FULLSCREEN` belongs to the menu-only `CMD_ENTER_FULLSCREEN`. `CMD_ICON_PAN`
= **36** belongs to no command: `icon_id_for_command()` returns 0 for it, and it is the
glyph of the label-only "Pan" header of the menu layout - a cross with an arrow head on
each end (`icon_pan_all` in `src/tools/icon-generator/glyphs.c`). `CMD_ICON_LAYERS` = **37**
is the "Layers" header of the menu and the glyph of the band's layer button: three
stacked sheets. `CMD_ICON_LAYER_ON` = **38** belongs to no
command either: it is the tick drawn beside a layer that is painted, and a hidden layer
gets no glyph at all. `CMD_ICON_LAYER_MARK` = **39** belongs to no command either: it is
the solid disc tangent to the top and right edges of the 16-unit grid - centre at grid
units 11.3, 4.7, radius 4.68 - drawn over the glyph of a
layer entry or of the band's layer button when the visibility shown differs from the
visibility the file itself gives. `icon_layer_mark_ink()` is its blue
(`0xD0,0x6F,0x2F` BGR), `test_icon_layer_mark_centre(x, y, size, &cx, &cy)` gives the centre
of the disc at that glyph's box.

`CMD_ICON_PLAY` = **40** and `CMD_ICON_PAUSE` = **41** are the two playback glyphs: a
triangle and two bars. `CMD_PLAY` and `CMD_PAUSE` carry them, `ui_bar_play_pause_glyph()`
returns whichever one the play/pause button shows - the pause mark while the media runs,
the play mark when it is stopped - and the header of the Play / pause sub-menu keeps the
combined `CMD_ICON_PLAY_PAUSE` glyph.

## The zoom-rule glyphs

All five draw the outlined square of `g_pane` - the display area - and put the rule
inside it: the letter `A` (auto-fit), a rect the size of the media (fit), a rect
covering the area (fill), the digits `100`, or a percent sign (a level of its own).

The generator writes a `.png` next to every `.ico`: its largest embedded size,
centred on a checkerboard (`tools\icon-generator\icons`, not embedded). Its glyph
geometry lives in `src/tools/icon-generator/glyphs.c`; `icon-generator.c` rasterises
and writes.

## Directional glyphs

Glyphs whose command has a direction (`cmd-pan-*`, `cmd-seek-*`) come from one
geometry: the generator mirrors its coordinates about the centre of the 16-unit
grid when the `dir` column of the icon table is 0, and leaves them as they are
when it is 1.

## The application icon

The group under `IDI_APP` = **1** is `app-icon.ico`, 16/24/32/48/64/128/256 px.
It is the first icon group of the executable, so Explorer shows it for the exe.
`window_create(title)` registers it on the window class through `app_icon_handle(px)`
— `LoadImage` on that group with `LR_SHARED`, the handle belongs to the system
and is never destroyed — at the sizes the shell draws icons at:
`GetSystemMetrics(SM_CXICON)` for `hIcon`, `SM_CXSMICON` for `hIconSm`.
`WM_DPICHANGED` reloads both with `GetSystemMetricsForDpi(...)` of the new DPI
and hands them to the window with `WM_SETICON`.

Its primitives carry their own ink and are painted in the order they are added.
Command glyphs stay white and are tinted by the UI.

## Coverage

Ink coverage comes from the alpha channel of a 32-bit image, or from the 1-bit
AND mask of any other one (a 0 bit is ink). `cell_coverage()` area-averages the
source pixels into the cell grid of the requested size, so a glyph is always
`size * size` coverage bytes: 0 empty, 255 full.

| Function | Behaviour |
|---|---|
| `test_icon_mask(cmd, size, out)` | writes `size*size` coverage bytes; returns false when the command has no glyph |
| `test_icon_mask_id(icon_id, size, out)` | the same for an icon resource id, which need not belong to a command |
| `icon_id_for_zoom_mode(mode)` | the glyph id of a zoom rule; the custom mark for `ZOOM_CUSTOM` |
| `icon_square_size(w, h, margin, dpi)` | largest square fitting a `w x h` box with `margin` logical px clear on each side; 0 when nothing is left |
| `icon_draw_id(dc, id, x, y, size, ink)` / `icon_draw(dc, cmd, ...)`, `ink` a `color_bgr` | blends the glyph in that ink over the pixels already there |
| `icon_draw_contrast_id(dc, id, x, y, size, dim)` / `icon_draw_contrast(dc, cmd, ...)` | same, with the ink chosen against that face; `dim` percent of that ink is mixed towards the face |
| `icons_shutdown()` | releases the scratch surface; called by `shutdown_all()` |

GDI has no alpha blending: the destination rectangle is BitBlt'd into one
reused scratch DIB, every cell mixed as `dst = (dst*(255-a) + ink*a)/255`, and
the rectangle blitted back. The store lock is held for that whole round trip,
so the scratch never grows or is replaced under a draw in progress.

## Ink choice

`icon_draw_contrast_id` takes the mean luminance of the glyph box: face ≥ 128 uses
`display-bg` as ink, face < 128 uses `text-fg`. When that ink is within 64
luminance of the face, black or white is used instead.

A disabled control draws its glyph dimmed: `DISABLED_INK_DIM` (60) percent of the
ink is replaced by the mean face colour. Disabled band buttons and greyed menu
entries both use that amount.

## Placement

- **Bar buttons** (`src/app/ui_bar.c`): the glyph is centred in the button with
  `BAR_ICON_MARGIN_LOGICAL` = 2 logical px clearance from the frame.
  `ui_bar_draw_item` paints the themed face first (normal/hot/pressed/disabled),
  then the glyph, so a disabled button shows its glyph on the disabled face.
  `test_ui_bar_control_glyph` reports the glyph box.
- **Menu entries** (`src/app/ui_menu.c`): the glyph is `MENU_ICON_LOGICAL` = 20
  logical px, placed `MENU_LEFT_LOGICAL` = 8 px from the left edge and
  vertically centred. Entry width = left margin + glyph + `MENU_GAP_LOGICAL` 8 +
  label + `MENU_RIGHT_LOGICAL` 8; height = glyph + 2 × `MENU_ITEM_PAD_LOGICAL` 4.
  `test_ui_menu_item_glyph(menu, index)` reports the box.
  A zoom-rule entry whose rule the media on screen is under draws a square behind
  its glyph: `MENU_ACTIVE_PAD_LOGICAL` = 2 logical px of clearance around the
  glyph, filled with the menu background mixed `MENU_ACTIVE_TINT` = 30 percent
  towards the entry's ink. `test_ui_menu_item_active(menu, index)` reports it.
