# Command glyphs and the application icon

Every command with a control carries a glyph embedded in the executable.

## Where they come from

`src/app/res.rc` embeds one ICON group per command, named by the numeric ids of
`src/app/icon_ids.h` (`CMD_ICON_PREV`, `CMD_ICON_ZOOM_IN`, …), each holding 16, 24,
32, 48, 64 and 96 px images. Commands whose action belongs to a dialog that is not on
screen (`CMD_NONE`, `CMD_RENAME_CONFIRM`, `CMD_RENAME_CANCEL`, `CMD_SETTINGS_CLOSE`)
have no glyph and no id. `src/app/icons.c` maps each `Command` to its id, and
`icon_image()` asks the system which image of the group best fits the requested size
(`LookupIconIdFromDirectoryEx`) and keeps it per command — the resource data is part of
the executable image and is used in place.

The generator writes a `.png` next to every `.ico`: its largest embedded size,
centred on a checkerboard (`tools\icon-generator\icons`, not embedded).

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
| `icon_square_size(w, h, margin, dpi)` | largest square fitting a `w x h` box with `margin` logical px clear on each side; 0 when nothing is left |
| `icon_draw(dc, cmd, x, y, size, r, g, b)` | blends the glyph in the given ink over the pixels already there |
| `icon_draw_contrast(dc, cmd, x, y, size, dim)` | same, with the ink chosen against that face; `dim` percent of that ink is mixed towards the face |
| `icons_shutdown()` | releases the scratch surface; called by `shutdown_all()` |

GDI has no alpha blending: the destination rectangle is BitBlt'd into one
reused scratch DIB, every cell mixed as `dst = (dst*(255-a) + ink*a)/255`, and
the rectangle blitted back.

## Ink choice

`icon_draw_contrast` takes the mean luminance of the glyph box: face ≥ 128 uses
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
