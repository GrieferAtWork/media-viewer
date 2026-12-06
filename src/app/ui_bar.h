#ifndef APP_UI_BAR_H
#define APP_UI_BAR_H

#include "definc.h"

#include <windows.h>
#include <stdbool.h>
#include "input.h"    /* Command */

#ifndef APP_WINDOW_FWD
#define APP_WINDOW_FWD
typedef struct Window Window;   /* opaque: the object window.c defines */
#endif /* APP_WINDOW_FWD */

/* --------------------------------------------------------------------------
   ui_bar.c - the control bar: real GDI child windows in a band at the bottom of
   the client area. Buttons are BS_OWNERDRAW (the system owns the control, this
   module paints its face and glyph); the window text is the accessible name.
   Visibility, geometry and enabled/disabled rules: doc/rendering.md.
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

#define UI_BAR_CONTROL_ID(slot) ((slot) + 1)

/* What ui_bar.c keeps for the control in a band slot. */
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

/* A control bar instance. Its controls live as long as the window they belong to. */
typedef struct UIBar {
    UIBarControl _controls[SLOT_COUNT];  /* one entry per band slot */
    HANDLE    _theme;                    /* [0..1] [owned] the "Button" theme class of the window */
    Window*   _owner_window;             /* [1..1] [const] the window the band sits in */
    WNDPROC   _stock_button_proc;        /* [0..1] the window proc the bar's buttons subclass */
    WNDPROC   _stock_slider_proc;        /* [0..1] the window proc the bar's track bars subclass */
    bool      _master_visible;         /* the switch fullscreen flips; the config rule is separate */
    bool      _media_has_audio;        /* the media on screen carries an audio track */
    bool      _volume_muted;           /* mute override over the volume level */
    bool      _seek_dragging;          /* a seek thumb drag is in progress */
    bool      _seek_drag_playing;      /* [valid_if(_seek_dragging)] the play state the drag paused */
} UIBar;

/* Create the bar's controls in `owner_window`. Idempotent. */
void ui_bar_init(UIBar* bar, Window* owner_window);

/* Release handles, bitmaps and labels and end the instance; the controls go with
   the window. */
void ui_bar_fini(UIBar* bar);

/* Master switch, which fullscreen flips. */
void  ui_bar_set_visible(UIBar* bar, bool visible);
bool  ui_bar_master_visible(UIBar* bar);  /* the switch alone, without the config rule */

/* Effective visibility: master switch AND config rule AND media kind. */
bool  ui_bar_is_visible(UIBar* bar);

int ui_bar_height(UIBar* bar);                       /* device px of the band; 0 when hidden */
int ui_bar_band_height(UIBar* bar, int client_h);    /* same, clamped to fit the client area */
int ui_bar_band_top(UIBar* bar, int client_h);       /* y where the band starts; -1 if none  */

/* Called from the composite: decides which controls are shown, positions them
   inside the band, and returns the band's top coordinate (-1 when hidden). */
int ui_bar_composite_band(UIBar* bar, int client_w, int client_h);

void ui_bar_repaint(UIBar* bar);               /* force controls to redraw           */

bool  ui_bar_has_audio(UIBar* bar);          /* true when the media carries an audio track */
void  ui_bar_media_has_audio(UIBar* bar, bool has_audio);  /* the media on screen: audio or not */

/* A new media item: the seek thumb starts at the first frame. */
void  ui_bar_restart_play_state(UIBar* bar);

/* Play/pause of the media on screen; only animated media is playable. */
bool  ui_bar_playable(UIBar* bar);
bool  ui_bar_playing(UIBar* bar);
bool  ui_bar_toggle_play_pause(UIBar* bar);

/* Seek and volume, tracked by the bar. A reversed seek range is normalised. */
void ui_bar_set_seek_range(UIBar* bar, int min_pos, int max_pos);
void ui_bar_set_seek(UIBar* bar, int pos);

/* Notifications from the seek and volume track bars. The seek bar takes its
   position from the control: WM_HSCROLL carries the thumb position in 16 bits. */
bool ui_bar_seek_scroll(UIBar* bar, int request);
bool ui_bar_volume_scroll(UIBar* bar, int request, int position);
void ui_bar_set_volume(UIBar* bar, int percent);     /* 0..100: the level, mute aside */
int  ui_bar_volume(UIBar* bar);                      /* the level the slider shows     */

/* Percent one Volume up/down action moves the thumb. */
#define UI_BAR_VOLUME_STEP 10

int  ui_bar_volume_step(UIBar* bar, int delta_percent);  /* +/- one step, clamped to 0..100 */
int  ui_bar_toggle_mute(UIBar* bar);                     /* the effective volume afterwards */

int  ui_bar_effective_volume(UIBar* bar);          /* 0 while muted, the level otherwise */

HWND  ui_bar_control(UIBar* bar, BarSlot slot);            /* the control of a band slot, or NULL */
Command ui_bar_command_for_id(UIBar* bar, int control_id); /* command of a bar control id    */

/* WM_DRAWITEM for one of the bar's buttons. */
void  ui_bar_draw_item(UIBar* bar, const DRAWITEMSTRUCT* dis);


#ifndef WITHOUT_TESTS
/* Media state the bar cannot derive from the media model on its own. */
void  test_ui_bar_media_has_audio(UIBar* bar, bool has_audio);

int  test_ui_bar_seek_position(UIBar* bar);

/* Mute is an override over the level, not a level of its own. */
bool test_ui_bar_volume_muted(UIBar* bar);

bool  test_ui_bar_control_shown(UIBar* bar, BarSlot slot); /* WS_VISIBLE bit of that control      */

bool  test_ui_bar_control_enabled(UIBar* bar, BarSlot slot);    /* true when clicking it does something */

/* Where the last layout put the control (client coords); false when it is not in
   the band. */
bool  test_ui_bar_control_geometry(UIBar* bar, BarSlot slot, int* x, int* y, int* w, int* h);

/* The glyph box inside a shown control's box (device px); false without a glyph. */
bool  test_ui_bar_control_glyph(UIBar* bar, BarSlot slot, int* gx, int* gy, int* gs);
#endif // !WITHOUT_TESTS
#endif
