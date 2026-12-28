#ifndef APP_ICONS_H
#define APP_ICONS_H

#include "definc.h"

#include <windows.h>
#include "input.h"    /* Command */
#include "config.h"   /* ZoomMode */
#include "pixel.h"    /* color_bgr: the ink of a glyph */

/* --------------------------------------------------------------------------
 * icons.c - command glyphs embedded in the exe as ICON resources (ids from
 * icon_ids.h). Ink is in RGB, coverage in alpha; icon_draw() blends through a
 * shared scratch DIB because GDI has no alpha blending. The glyph cache and
 * that scratch surface live in one process-wide store whose lock every entry
 * point takes itself, so drawing from several windows on several threads is
 * safe. doc/icons.md.
 * -------------------------------------------------------------------------- */

/* The application icon (resource id 1 in src/app/res.rc), taken from the image
 * of its group that best fits `px`. NULL when the executable carries none. The
 * handle is system-shared and must not be destroyed. */
HICON app_icon_handle(int px);

/* How far a disabled control's ink is dimmed towards its own surface: 60
 * percent of the surface, 40 percent of the ink. Greyed menu entries and
 * disabled band buttons both use it. */
#define DISABLED_INK_DIM 60

/* Largest square glyph that fits a w x h box with `margin` logical pixels of
 * clearance on every side. 0 when the box is too small for any glyph. */
int icon_square_size(int w, int h, int margin_logical, UINT dpi);

/* The glyph of a zoom rule: one of the four special modes, or the mark of a
 * zoom level of its own. */
int icon_id_for_zoom_mode(ZoomMode mode);

/* The icon resource id of a command's glyph, 0 when it carries none. */
int icon_id_for_command(Command cmd);

/* Paint the glyph of an icon resource id (icon_ids.h) at (x,y) in the given
 * ink, blended over what `dc` already shows there. [lock]: safe from any
 * thread. */
bool icon_draw_id(HDC dc, int icon_id, int x, int y, int size, color_bgr ink);

/* Paint a command's glyph at (x,y) in the given ink, blended over what `dc`
 * already shows there. [lock] */
bool icon_draw(HDC dc, Command cmd, int x, int y, int size, color_bgr ink);

/* The mark that says a layer selection differs from the visibility the file
 * gives: a solid disc in the top-right corner of the glyph box at (x, y) of
 * side `size`, drawn over whatever glyph is already there. [lock] */
bool icon_draw_layer_mark(HDC dc, int x, int y, int size);

/* The ink of that mark, and the centre of its disc inside the box. */
color_bgr icon_layer_mark_ink(void);
#ifndef WITHOUT_TESTS
void      test_icon_layer_mark_centre(int x, int y, int size, int* cx, int* cy);
#endif // !WITHOUT_TESTS

/* Same, with the ink chosen so it contrasts with the pixels already in the
 * rectangle: dark ink on a light face, light ink on a dark one. `dim` mixes
 * that ink `dim` percent towards the face - 0 for full strength, 60 is the
 * dimming a disabled control uses. [lock] */
bool icon_draw_contrast_id(const Config* cfg, HDC dc, int icon_id, int x, int y, int size, int dim);
bool icon_draw_contrast(const Config* cfg, HDC dc, Command cmd, int x, int y, int size, int dim);

/* Release the scratch surface used for blending: called once, at process exit,
 * after every window is gone. */
void icons_shutdown(void);


#ifndef WITHOUT_TESTS
/* Coverage of the glyph at `size` device pixels: size*size bytes, 0 empty,
 * 255 fully covered. false when there is no glyph for the command. */
bool test_icon_mask(Command cmd, int size, unsigned char* out);

/* Same for an icon resource id (icon_ids.h), which need not belong to a
 * command. */
bool test_icon_mask_id(int icon_id, int size, unsigned char* out);
#endif // !WITHOUT_TESTS
#endif
