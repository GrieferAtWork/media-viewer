#ifndef APP_UI_BAR_H
#define APP_UI_BAR_H

#include "definc.h"
//

#include <windows.h>
#include <stdbool.h>
#include "input.h"    /* Command */

/* --------------------------------------------------------------------------
   ui_bar.c - the control bar: real GDI child windows laid out inside a band
   at the bottom of the client area.

   | control     | class      | slot          | shown when                    |
   |-------------|------------|-------------|-------------------------------|
   | Prev / Next | BUTTON     | PREV/NEXT   | the bar is visible            |
   | Fullscreen  | BUTTON     | FULLSCREEN  | the bar is visible            |
   | Play/Pause  | BUTTON     | PLAYPAUSE   | the media animates            |
   | Seek        | SCROLLBAR  | SEEK        | the media animates            |
   | Zoom cycle  | BUTTON     | ZOOMFIT     | the media is not pure text    |
   | Zoom in/out | BUTTON     | ZOOMIN/OUT  | the media is not pure text    |
   | Volume      | SCROLLBAR  | VOLUME      | the media has an audio track  |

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
typedef enum BarSlot {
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
} BarSlot;

/* The hMenu/WM_COMMAND id of a band slot. */
#define UI_BAR_CONTROL_ID(slot) ((slot) + 1)

void ui_bar_create(void);

/* Master switch. Fullscreen sets it to false when the config asks for it. */
void  ui_bar_set_visible(bool visible);
bool  ui_bar_master_visible(void);  /* the switch alone, without the config rule */

/* Effective visibility: master switch AND config rule AND media kind. */
bool  ui_bar_is_visible(void);

int ui_bar_height(void);                 /* device px of the band; 0 when hidden */
int ui_bar_band_height(int client_h);    /* same, clamped to fit the client area */
int ui_bar_band_top(int client_h);       /* y where the band starts; -1 if none  */

/* Called from the composite: decides which controls are shown, positions them
   inside the band, and returns the band's top coordinate (-1 when hidden). */
int ui_bar_composite_band(int client_w, int client_h);

void ui_bar_repaint(void);               /* force controls to redraw           */

/* Media state the bar cannot derive from the media model on its own. */
void  test_ui_bar_media_has_audio(bool has_audio);
bool  ui_bar_has_audio(void);          /* true when the media carries an audio track */

/* A new media item: the seek thumb starts at the first frame. */
void  ui_bar_restart_play_state(void);

/* Play/pause state of the media currently on screen: playback owns it. Only
   animated media has a playing state, so ui_bar_playable() is false for a still
   image or text and the toggle then changes nothing. */
bool  ui_bar_playable(void);
bool  ui_bar_playing(void);
bool  ui_bar_toggle_play_pause(void);

/* Seek and volume, tracked by the bar so the controls and the tests agree. A
   reversed seek range is normalised to min..max. */
void ui_bar_set_seek_range(int min_pos, int max_pos);
void ui_bar_set_seek(int pos);
int  test_ui_bar_seek_position(void);

/* A notification from the seek track bar. Holding the thumb pauses playback
   for the length of the drag; TB_ENDTRACK brings the play state back. */
bool ui_bar_seek_scroll(int request, int position);
bool ui_bar_volume_scroll(int request, int position);
void ui_bar_set_volume(int percent);     /* 0..100: the level, mute aside */
int  ui_bar_volume(void);                /* the level the slider shows     */

/* One Volume up/down action moves the thumb by this many percent. */
#define UI_BAR_VOLUME_STEP 10

int  ui_bar_volume_step(int delta_percent);  /* +/- one step, clamped to 0..100 */
int  ui_bar_toggle_mute(void);               /* the effective volume afterwards */

/* Mute is an override over the level, not a level of its own: the slider keeps
   showing the unmuted level, and setting a level clears the override. */
bool test_ui_bar_volume_muted(void);
int  ui_bar_effective_volume(void);          /* 0 while muted, the level otherwise */

HWND  ui_bar_control(BarSlot slot);      /* the control of a band slot, or NULL */
bool  test_ui_bar_control_shown(BarSlot slot);/* WS_VISIBLE bit of that control      */
Command ui_bar_command_for_id(int control_id); /* command of a bar control id    */
bool  test_ui_bar_control_enabled(BarSlot slot);    /* true when clicking it does something */

/* Where the last layout put the control, in client coordinates: false when the
   control is not part of the band right now. */
bool  test_ui_bar_control_geometry(BarSlot slot, int* x, int* y, int* w, int* h);

/* WM_DRAWITEM for one of the bar's buttons. */
void  ui_bar_draw_item(const DRAWITEMSTRUCT* dis);

/* Where the glyph of a shown control sits inside its own box (device px,
   relative to the control's top-left): false when it has no glyph. */
bool  test_ui_bar_control_glyph(BarSlot slot, int* gx, int* gy, int* gs);

void ui_bar_shutdown(void);                 /* release GDI objects              */

#endif
