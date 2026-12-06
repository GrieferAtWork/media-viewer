#ifndef APP_MEDIA_OVERLAY_H
#define APP_MEDIA_OVERLAY_H

#include "definc.h"

#include <windows.h>

#ifndef APP_WINDOW_FWD
#define APP_WINDOW_FWD
typedef struct Window Window;   /* opaque: the object window.c defines */
#endif /* APP_WINDOW_FWD */

/* --------------------------------------------------------------------------
   media_overlay.c - what a media area shows when it has no pixels of its own:
   the overlay of a decode in flight, and the error text of a failed load with
   its "Open Externally" button. Both are drawn inside the area at (ox, oy).

   An overlay is an object the caller keeps storage for: media_overlay_init
   prepares it, media_overlay_fini destroys its button and ends the instance, and
   every other call works on the instance it is given, so any number of overlays
   can live in one process. The media item (media.c) owns the overlay of the media
   area on screen.
   -------------------------------------------------------------------------- */

/* One overlay. Its members belong to media_overlay.c. */
typedef struct MediaOverlay {
    HWND _open_externally_button;   /* [0..1] [owned] the "Open Externally" control,
                                     * created when an error view is drawn */
} MediaOverlay;

/* An overlay with no button yet. */
void media_overlay_init(MediaOverlay* overlay);

/* Destroy the button; the storage belongs to the caller. */
void media_overlay_fini(MediaOverlay* overlay);

/* `error_text` centred in the area, the button under it. `parent` is the window
   the button belongs to. */
/* The error text of a failed load, with its "Open Externally" button attached
   to `window`. */
void media_overlay_draw_error(MediaOverlay* overlay, Window* window, HDC dc,
                              int area_w, int area_h, int ox, int oy,
                              const char* error_text);

/* Hide the button: it is shown only while an item failed to decode. */
void media_overlay_hide_open_button(MediaOverlay* overlay);

/* The "Loading..." text with its shadow, centred in the area. */
void media_overlay_draw_loading(Window* window, HDC dc, int area_w, int area_h,
                                    int ox, int oy);

/* The RGB of the ink the "Loading..." overlay's shadow is drawn in: black when
   the configured text colour is light, white when it is dark. */
void media_overlay_shadow_rgb(int* r, int* g, int* b);


#ifndef WITHOUT_TESTS
/* The "Open Externally" control of this overlay: a real GDI button, NULL until
   an error view is drawn. */
HWND test_media_open_button(const MediaOverlay* overlay);
#endif // !WITHOUT_TESTS
#endif
