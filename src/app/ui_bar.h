#ifndef APP_UI_BAR_H
#define APP_UI_BAR_H

#include "definc.h"
//

#include <windows.h>

/* --------------------------------------------------------------------------
   ui_bar.c - the control bar: real GDI child windows laid out inside a band
   at the bottom of the client area.

   | control     | class      | id          | shown when                    |
   |-------------|------------|-------------|-------------------------------|
   | Prev / Next | BUTTON     | prev/next   | the bar is visible            |
   | Fullscreen  | BUTTON     | fullscreen  | the bar is visible            |
   | Play/Pause  | BUTTON     | playpause   | the media animates            |
   | Seek        | SCROLLBAR  | seek        | the media animates            |
   | Zoom cycle  | BUTTON     | zoomfit     | the media is not pure text    |
   | Zoom in/out | BUTTON     | zoomin/out  | the media is not pure text    |
   | Volume      | SCROLLBAR  | volume      | the media has an audio track  |

   Buttons are BS_OWNERDRAW: Windows owns the control, while the frame and the
    glyph of the command it carries are painted here. The window text of a
    button is its accessible name, never painted text.

    Visibility is decided by three inputs:
      - config "control-bar-visibility": never / video+animation / always
      - the current media: with "video+animation" the bar is shown only for
        animated media (video, gif, apng); still images and text hide it.
        Before any media is loaded the bar is shown - it is the window shell.
      - fullscreen, which hides the bar when "fullscreen-hides-bar" is true.

   A control is *enabled* only when the action it triggers is possible: Prev
   and Next follow the view-order's neighbour rules and the loop config. A
   hidden or disabled control dispatches no command: `ui_bar_command_for_id()`
   reports CMD_NONE for it, so a `WM_COMMAND` carrying its id does nothing.

   Geometry and fonts come from config(); heights are device pixels and are
   always the config value scaled by the window's DPI.
   -------------------------------------------------------------------------- */

/* The band's controls, left to right. A control's WM_COMMAND id is slot + 1. */
enum BarSlot {
    SLOT_PREV,
    SLOT_NEXT,
    SLOT_FULLSCREEN,
    SLOT_PLAYPAUSE,
    SLOT_SEEK,
    SLOT_ZOOMFIT,
    SLOT_ZOOMIN,
    SLOT_ZOOMOUT,
    SLOT_VOLUME,
    SLOT_COUNT
};

/* The hMenu/WM_COMMAND id of a band slot. */
#define UI_BAR_CONTROL_ID(slot) ((slot) + 1)

void ui_bar_create(void);

/* Master switch. Fullscreen sets it to 0 when the config asks for it. */
void ui_bar_set_visible(int visible);
int  ui_bar_master_visible(void);   /* the switch alone, without the config rule */

/* Effective visibility: master switch AND config rule AND media kind. */
int ui_bar_is_visible(void);

int ui_bar_height(void);                 /* device px of the band; 0 when hidden */
int ui_bar_band_height(int client_h);    /* same, clamped to fit the client area */
int ui_bar_band_top(int client_h);       /* y where the band starts; -1 if none  */

/* Called from the composite: decides which controls are shown, positions them
   inside the band, and returns the band's top coordinate (-1 when hidden). */
int ui_bar_composite_band(int client_w, int client_h);

void ui_bar_repaint(void);               /* force controls to redraw           */

/* Media state, set by the media model. */
void ui_bar_media_loaded(int loaded);
void ui_bar_media_animated(int animated);
void ui_bar_media_has_audio(int has_audio);
int  ui_bar_has_audio(void);           /* 1 when the media carries an audio track */

/* A new media item: the playing state restarts from the autoplay config. A
   preview of the same file promoted to the full media is not a new item. */
void ui_bar_restart_play_state(void);

/* Play/pause state of the media currently on screen. Only animated media has a
   playing state: ui_bar_playable() is 0 for a still image or text, and the
   toggle then changes nothing. */
int  ui_bar_playable(void);
int  ui_bar_playing(void);
void ui_bar_set_playing(int playing);
int  ui_bar_toggle_play_pause(void);

/* Seek and volume, tracked by the bar so the controls and the tests agree. A
   reversed seek range is normalised to min..max. */
void ui_bar_set_seek_range(int min_pos, int max_pos);
void ui_bar_set_seek(int pos);
int  ui_bar_seek_position(void);
void ui_bar_set_volume(int percent);     /* 0..100 */
int  ui_bar_volume(void);

/* One Volume up/down action moves the thumb by this many percent. */
#define UI_BAR_VOLUME_STEP 10

int  ui_bar_volume_step(int delta_percent);  /* +/- one step, clamped to 0..100 */
int  ui_bar_toggle_mute(void);               /* 0, or back to 100 when already 0 */

HWND ui_bar_control(const char* id);        /* stable id -> HWND, or NULL       */
int  ui_bar_control_shown(const char* id);  /* WS_VISIBLE bit of that control   */
int  ui_bar_command_for_id(int control_id); /* command of a bar control id      */
int  ui_bar_control_enabled(const char* id);/* 1 when clicking it does something*/

/* Where the last layout put the control, in client coordinates: 0 when the
   control is not part of the band right now. */
int  ui_bar_control_geometry(const char* id, int* x, int* y, int* w, int* h);

/* WM_DRAWITEM for one of the bar's buttons. */
void ui_bar_draw_item(const DRAWITEMSTRUCT* dis);

/* Where the glyph of a shown control sits inside its own box (device px,
   relative to the control's top-left): 0 when it has no glyph. */
int  ui_bar_control_glyph(const char* id, int* gx, int* gy, int* gs);

/* Paint a control into a heap-allocated RGBA buffer (w*h*4 bytes) using the
   same code WM_DRAWITEM runs - a control the window never showed can still be
   inspected pixel by pixel. Returns 0 when the control is not part of the band. */
int  ui_bar_render_control(const char* id, unsigned char** rgba, int* w, int* h);

void ui_bar_shutdown(void);                 /* release GDI objects              */

#endif
