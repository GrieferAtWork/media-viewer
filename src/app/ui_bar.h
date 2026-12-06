#ifndef APP_UI_BAR_H
#define APP_UI_BAR_H

#include "definc.h"
//

#include <windows.h>
#include <stdbool.h>
#include "input.h"    /* Command */

#ifndef APP_WINDOW_FWD
#define APP_WINDOW_FWD
typedef struct Window Window;   /* opaque: the object window.c defines */
#endif /* APP_WINDOW_FWD */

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

   A bar is an object: the caller owns its storage, ui_bar_init() fills it and
   ui_bar_fini() ends it, and every call below works on the instance handed
   to it - so any number of bars can live in one process at the same time.
   window.c owns the bar of its window and hands it out with window_bar(); the
   instance keeps that window and asks it every media and DPI question.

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

   Every member of UIBar and UIBarControl is private to ui_bar.c.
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

/* One band slot and everything ui_bar.c keeps for the control in it. */
typedef struct UIBarControl {
    HWND    _hwnd;              /* [0..1] the child window of this control */
    int     _control_id;        /* [const] WM_COMMAND id: UI_BAR_CONTROL_ID(slot) */
    bool    _is_slider;         /* [const] a track bar (seek, volume), not a button */
    Command _command;           /* [const] what a click runs; CMD_NONE for a slider */
    bool    _hot;               /* the pointer is over this button */
    int     _x, _y, _w, _h;     /* [valid_if(_hwnd != NULL)] box of the last layout, client px */
    char*   _label;             /* [0..1] [owned] the button's accessible name */
    int     _min, _max, _pos;   /* sliders: range and thumb, kept normalised
                                   so _min <= _pos <= _max */
    bool    _configured;        /* _min/_max/_pos were pushed into the control */
    HDC     _face_dc;           /* [0..1] [owned] the button's face, painted whole off-screen */
    HBITMAP _face_bmp;          /* [0..1] [owned] the bitmap _face_dc selects */
    int     _face_w, _face_h;   /* [valid_if(_face_bmp != NULL)] size of that bitmap */
    int     _face_stamp;        /* the appearance _face_dc was last painted for */
} UIBarControl;

/* A control bar instance. Its controls exist as long as the window the bar was
   built into does; ui_bar_fini() releases what the bar owns and ends the
   instance. */
typedef struct UIBar {
    UIBarControl _controls[SLOT_COUNT];  /* one entry per band slot */
    HANDLE    _theme;                  /* [0..1] [owned] the "Button" theme class of the window */
    Window*   _owner_window;           /* [1..1] [const] the window the band sits in */
    WNDPROC   _stock_button_proc;      /* [0..1] the window proc the bar's buttons subclass */
    WNDPROC   _stock_slider_proc;      /* [0..1] the window proc the bar's track bars subclass */
    bool      _master_visible;         /* the switch fullscreen flips; the config rule is separate */
    bool      _media_has_audio;        /* the media on screen carries an audio track */
    bool      _volume_muted;           /* mute override over the volume level */
    bool      _seek_dragging;          /* a seek thumb drag is in progress */
    bool      _seek_drag_playing;      /* [valid_if(_seek_dragging)] the play state the drag paused */
} UIBar;

/* Create this bar's controls as children of `owner_window`. Idempotent: a slot
   whose control already exists is left alone. */
void ui_bar_init(UIBar* bar, Window* owner_window);

/* Release everything the bar owns and end the instance: its controls go with the
   window that holds them, so only handles, bitmaps and labels are freed here. */
void ui_bar_fini(UIBar* bar);

/* Master switch. Fullscreen sets it to false when the config asks for it. */
void  ui_bar_set_visible(UIBar* bar, bool visible);
bool  ui_bar_master_visible(UIBar* bar);  /* the switch alone, without the config rule */

/* Effective visibility: master switch AND config rule AND media kind. */
bool  ui_bar_is_visible(UIBar* bar);

int ui_bar_height(UIBar* bar);                 /* device px of the band; 0 when hidden */
int ui_bar_band_height(UIBar* bar, int client_h);    /* same, clamped to fit the client area */
int ui_bar_band_top(UIBar* bar, int client_h);       /* y where the band starts; -1 if none  */

/* Called from the composite: decides which controls are shown, positions them
   inside the band, and returns the band's top coordinate (-1 when hidden). */
int ui_bar_composite_band(UIBar* bar, int client_w, int client_h);

void ui_bar_repaint(UIBar* bar);               /* force controls to redraw           */

bool  ui_bar_has_audio(UIBar* bar);          /* true when the media carries an audio track */

/* A new media item: the seek thumb starts at the first frame. */
void  ui_bar_restart_play_state(UIBar* bar);

/* Play/pause state of the media currently on screen: playback owns it. Only
   animated media has a playing state, so ui_bar_playable() is false for a still
   image or text and the toggle then changes nothing. */
bool  ui_bar_playable(UIBar* bar);
bool  ui_bar_playing(UIBar* bar);
bool  ui_bar_toggle_play_pause(UIBar* bar);

/* Seek and volume, tracked by the bar so the controls and the tests agree. A
   reversed seek range is normalised to min..max. */
void ui_bar_set_seek_range(UIBar* bar, int min_pos, int max_pos);
void ui_bar_set_seek(UIBar* bar, int pos);

/* A notification from the seek track bar. Holding the thumb pauses playback
   for the length of the drag; TB_ENDTRACK brings the play state back. */
bool ui_bar_seek_scroll(UIBar* bar, int request, int position);
bool ui_bar_volume_scroll(UIBar* bar, int request, int position);
void ui_bar_set_volume(UIBar* bar, int percent);     /* 0..100: the level, mute aside */
int  ui_bar_volume(UIBar* bar);                      /* the level the slider shows     */

/* One Volume up/down action moves the thumb by this many percent. */
#define UI_BAR_VOLUME_STEP 10

int  ui_bar_volume_step(UIBar* bar, int delta_percent);  /* +/- one step, clamped to 0..100 */
int  ui_bar_toggle_mute(UIBar* bar);                     /* the effective volume afterwards */

int  ui_bar_effective_volume(UIBar* bar);          /* 0 while muted, the level otherwise */

HWND  ui_bar_control(UIBar* bar, BarSlot slot);   /* the control of a band slot, or NULL */
Command ui_bar_command_for_id(UIBar* bar, int control_id); /* command of a bar control id    */

/* WM_DRAWITEM for one of the bar's buttons. */
void  ui_bar_draw_item(UIBar* bar, const DRAWITEMSTRUCT* dis);


#ifndef WITHOUT_TESTS
/* Media state the bar cannot derive from the media model on its own. */
void  test_ui_bar_media_has_audio(UIBar* bar, bool has_audio);

int  test_ui_bar_seek_position(UIBar* bar);

/* Mute is an override over the level, not a level of its own: the slider keeps
   showing the unmuted level, and setting a level clears the override. */
bool test_ui_bar_volume_muted(UIBar* bar);

bool  test_ui_bar_control_shown(UIBar* bar, BarSlot slot); /* WS_VISIBLE bit of that control      */

bool  test_ui_bar_control_enabled(UIBar* bar, BarSlot slot);    /* true when clicking it does something */

/* Where the last layout put the control, in client coordinates: false when the
   control is not part of the band right now. */
bool  test_ui_bar_control_geometry(UIBar* bar, BarSlot slot, int* x, int* y, int* w, int* h);

/* Where the glyph of a shown control sits inside its own box (device px,
   relative to the control's top-left): false when it has no glyph. */
bool  test_ui_bar_control_glyph(UIBar* bar, BarSlot slot, int* gx, int* gy, int* gs);
#endif // !WITHOUT_TESTS
#endif
