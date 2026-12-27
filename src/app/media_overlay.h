#ifndef APP_MEDIA_OVERLAY_H
#define APP_MEDIA_OVERLAY_H

#include "definc.h"

#include <windows.h>
#include <uxtheme.h>   /* HTHEME: the "Button" theme of the error view's controls */
#include "config.h"   /* Config: the colours and padding an overlay draws with */
#include "gpu.h"      /* GpuRenderer, GpuPicture: a pane overlay the device centres */

#ifndef APP_WINDOW_FWD
#define APP_WINDOW_FWD
typedef struct Window Window;   /* opaque: the object window.c defines */
#endif /* APP_WINDOW_FWD */

/* --------------------------------------------------------------------------
 * media_overlay.c - what the display area shows when it has no pixels: the
 * "Loading..." overlay, or a failed load's error text with its "Open Externally"
 * and "Retry" buttons. media.c owns the overlay of the item on screen. doc/media.md.
 * -------------------------------------------------------------------------- */

/* Logical pixels of clearance between an error view control's glyph and its
 * frame. */
#define ERROR_ICON_MARGIN_LOGICAL 2

/* Logical pixels between the two controls of the error view. */
#define ERROR_BUTTON_GAP_LOGICAL 8

/* The text a decode in flight letters over the media it has not reached. */
#define OVERLAY_LOADING_TEXT L"Loading..."

/* One overlay. Its members belong to media_overlay.c. */
typedef struct MediaOverlay {
    HWND _open_externally_button;   /* [0..1] [owned] the "Open Externally" control,
                                     * created when an error view is drawn */
    HWND _retry_button;             /* [0..1] [owned] the "Retry" control beside it,
                                     * created when an error view is drawn */
    bool _open_hot;                 /* the pointer is over the "Open Externally" control */
    bool _retry_hot;                /* the pointer is over the "Retry" control */
    WNDPROC _stock_button_proc;     /* [0..1] the stock BUTTON window proc the hot
                                     * state of the controls is layered on */
    HTHEME _button_theme;           /* [0..1] the "Button" theme of the window the
                                     * controls belong to, opened on the first paint */
} MediaOverlay;

/* An overlay with no buttons yet. */
void media_overlay_init(MediaOverlay* overlay);

/* Destroy the buttons; the storage belongs to the caller. */
void media_overlay_fini(MediaOverlay* overlay);

/* The error text of a failed load. `area_w`/`area_h` is the display area; `ox`/`oy`
 * is where it sits in the picture `dc` paints, `client_x`/`client_y` where it sits
 * in the window's client area - the controls are real windows, so they are placed
 * in client coordinates. `controls` says whether the item that failed is on screen:
 * only then do its "Open Externally" and "Retry" buttons appear under the text,
 * side by side; otherwise both are hidden. */
void media_overlay_draw_error(MediaOverlay* overlay, Window* window, HDC dc,
                              int area_w, int area_h, int ox, int oy,
                              int client_x, int client_y,
                              const char* error_text, bool controls);

/* Hide both buttons: they are shown only while an item failed to decode. */
void media_overlay_hide_error_buttons(MediaOverlay* overlay);

/* WM_DRAWITEM for one of the error view's controls: the themed face of a push
 * button and the glyph of the command it runs, drawn like a control-bar button.
 * The control's id is `MENU_COMMAND_BASE + Command`. */
void media_overlay_draw_button(MediaOverlay* overlay, Window* window,
                               const DRAWITEMSTRUCT* dis);

/* The "Loading..." text with its shadow, centred in the area. */
void media_overlay_draw_loading(Window* window, HDC dc, int area_w, int area_h,
                                    int ox, int oy);

/* The ink the "Loading..." overlay's shadow is drawn in: black when the
 * configured text colour is light, white when it is dark. */
color_bgr media_overlay_shadow_color(const Config* cfg);

/* The same text as a picture the media pane can centre over what it draws:
 * glyphs lettered by GDI, held as premultiplied ink with its coverage in alpha,
 * sized to the glyphs (plus the shadow's pixel when `shadow` is set). NULL when
 * the device refuses it; whoever gets a picture owns it. */
GpuPicture* media_overlay_picture(Window* window, GpuRenderer* gpu,
                                  const wchar_t* wide, bool shadow);


#ifndef WITHOUT_TESTS
/* The "Open Externally" control of this overlay: a real GDI button, NULL until
 * an error view is drawn. */
HWND test_media_open_button(const MediaOverlay* overlay);

/* The "Retry" control of this overlay, likewise. */
HWND test_media_retry_button(const MediaOverlay* overlay);
#endif // !WITHOUT_TESTS
#endif
