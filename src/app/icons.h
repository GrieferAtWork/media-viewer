#ifndef APP_ICONS_H
#define APP_ICONS_H

#include "definc.h"
//

#include <windows.h>
#include "input.h"

/* --------------------------------------------------------------------------
   icons.c - the command glyphs.

   Each command that has an icon is embedded in the executable as an ICON group
   whose id comes from src/app/icon_ids.h (src/app/res.rc). A glyph carries its
   ink in the RGB channels and its coverage in the alpha channel, so only the
   coverage is read and the caller decides the ink colour. The resource data
   lives in the executable image, so it is used in place - no copies, no freeing.

   GDI has no alpha blending: drawing reads the destination rectangle into a
   scratch DIB, mixes the ink into it with the mask, and blits the result back.
   That scratch is a single surface, reused for every glyph and released by
   icons_shutdown().
   -------------------------------------------------------------------------- */

/* The application icon (resource id 1 in src/app/res.rc), taken from the image
   of its group that best fits `px`. NULL when the executable carries none. The
   handle is system-shared and must not be destroyed. */
HICON app_icon_handle(int px);

/* How far a disabled control's ink is dimmed towards its own surface: 60
   percent of the surface, 40 percent of the ink. Greyed menu entries and
   disabled band buttons both use it. */
#define DISABLED_INK_DIM 60

/* Largest square glyph that fits a w x h box with `margin` logical pixels of
   clearance on every side. 0 when the box is too small for any glyph. */
int icon_square_size(int w, int h, int margin_logical, UINT dpi);

/* Paint the glyph at (x,y) in the given ink, blended over what `dc` already
   shows there. */
bool icon_draw(HDC dc, Command cmd, int x, int y, int size,
               unsigned char ink_r, unsigned char ink_g, unsigned char ink_b);

/* Same, with the ink chosen so it contrasts with the pixels already in the
   rectangle: dark ink on a light face, light ink on a dark one. `dim` mixes
   that ink `dim` percent towards the face - 0 for full strength, 60 is the
   dimming a disabled control uses. */
bool icon_draw_contrast(HDC dc, Command cmd, int x, int y, int size, int dim);

/* Release the scratch surface used for blending. */
void icons_shutdown(void);


#ifndef WITHOUT_TESTS
/* Coverage of the glyph at `size` device pixels: size*size bytes, 0 empty,
   255 fully covered. false when there is no glyph for the command. */
bool test_icon_mask(Command cmd, int size, unsigned char* out);
#endif // !WITHOUT_TESTS
#endif
