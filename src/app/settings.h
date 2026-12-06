#ifndef APP_SETTINGS_H
#define APP_SETTINGS_H

#include "definc.h"
//

/* --------------------------------------------------------------------------
   settings.c - every tunable the UI reads, in one place.

    Rule: no UI module hard-codes a colour, size or font. It reads it from
    settings(). A setter takes effect on the next ui_invalidate() - the window
    does not have to be recreated.
   -------------------------------------------------------------------------- */

typedef struct Settings {
    /* Colours (RGB). */
    unsigned char display_bg[3];   /* everything that is not media or UI   */
    unsigned char bar_bg[3];       /* the control-bar band                 */
    unsigned char text_fg[3];      /* status / error text                  */
    unsigned char media_bg[3];     /* solid "media background" colour      */

    /* Geometry, in logical (96 dpi) pixels; scaled per window by DPI. */
    int logical_w;                 /* default client width                 */
    int logical_h;                 /* default client height                */
    int bar_height;                /* control-bar band, never smaller than
                                      button_h + 2 * bar_pad                */
    int bar_pad;                   /* padding inside the band              */
    int button_w;                  /* default control width                */
    int button_h;                  /* default control height               */

    /* Fonts, in logical pixels. */
    int font_size;                 /* status / text-view font              */
    int ui_font_size;              /* control-bar button font              */

    /* Behaviour. */
    int fullscreen_hides_bar;      /* entering fullscreen hides the bar    */
} Settings;

const Settings* settings(void);

void settings_set_display_background(int r, int g, int b);
void settings_set_bar_background(int r, int g, int b);
void settings_set_text_colour(int r, int g, int b);
void settings_set_media_background(int r, int g, int b);

void settings_set_client_size(int logical_w, int logical_h);
void settings_set_bar_height(int logical_px);
void settings_set_bar_pad(int logical_px);
void settings_set_button_size(int logical_w, int logical_h);
void settings_set_font_size(int logical_px);
void settings_set_ui_font_size(int logical_px);
void settings_set_fullscreen_hides_bar(int on);

/* Restore the built-in defaults. */
void settings_reset(void);

#endif
