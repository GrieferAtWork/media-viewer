#ifndef APP_UI_BAR_H
#define APP_UI_BAR_H

#include "definc.h"
#include "application_windows.h"

#include <windows.h>
#include <stdbool.h>
#include "input.h"    /* Command */

#ifndef APP_WINDOW_FWD
#define APP_WINDOW_FWD
typedef struct Window Window;   /* opaque: the object window.c defines */
#endif /* APP_WINDOW_FWD */

/* --------------------------------------------------------------------------
 * ui_bar.c - the control bar: real GDI child windows in a band at the bottom of
 * the client area. Buttons are BS_OWNERDRAW (the system owns the control, this
 * module paints its face and glyph); the window text is the accessible name.
 * Visibility, geometry and enabled/disabled rules: doc/rendering.md.
 * -------------------------------------------------------------------------- */

/* The band's controls, left to right. A control's WM_COMMAND id is slot + 1. */
typedef enum BarSlot {
    SLOT_PREV,
    SLOT_NEXT,
    SLOT_FULLSCREEN,
    SLOT_PLAYPAUSE,
    SLOT_SEEK,
    SLOT_TIME,      /* the lettered label beside the seek bar: current / total */
    SLOT_ZOOMFIT,
    SLOT_ZOOMIN,
    SLOT_ZOOMOUT,
    SLOT_VOLUME,
    SLOT_LAYERS,    /* the button that opens the layer list, kept apart at the end */
    SLOT_COUNT
} BarSlot;

#define UI_BAR_CONTROL_ID(slot) ((slot) + 1)

/* The client area as the control bar divides it. Both boxes are client
 * coordinates; an empty band means no bar. `band` is flush with the edge the
 * bar sits on, `display` is the client area left over for the media. */
typedef struct BarAreas {
    int client_w, client_h;   /* the client area the bar sits in */
    RECT band;                /* the control bar; empty when there is none */
    RECT display;             /* the display area: where media is shown */
} BarAreas;

/* Shown = the WS_VISIBLE style bit. IsWindowVisible() also checks ancestors. */
static inline bool control_is_shown(HWND h)
{
    if (!h) return false;
    return (app_GetWindowLongPtrW(mainthread_try_getapp(), h, GWL_STYLE) & WS_VISIBLE) != 0;
}

/* What ui_bar.c keeps for the control in a band slot. */
typedef struct UIBarControl {
    HWND    _hwnd;              /* [0..1] the child window of this control */
    int     _control_id;        /* [const] WM_COMMAND id: UI_BAR_CONTROL_ID(slot) */
    bool    _is_slider;         /* [const] a track bar (seek, volume), not a button */
    bool    _is_text;           /* [const] a button lettered with its label (the time label) */
    Command _command;           /* [const] what a click runs; CMD_NONE for a slider */
    bool    _hot;               /* the pointer is over this button */
    int     _x, _y, _w, _h;     /* [valid_if(_hwnd != NULL)] box of the last layout, client px */
    char*   _label;             /* [0..1] [owned] the button's accessible name */
    unsigned int _label_hash;   /* changes whenever _label does: repaints a lettered face */
    int     _min, _max, _pos;   /* sliders: range and thumb, kept normalised
                                 * so _min <= _pos <= _max */
    bool    _mirrored;          /* sliders: the thumb counts from the far end of
                                 * the bar, so the control holds max - pos */
    bool    _vertical;          /* sliders: a vertical track bar */
    bool    _configured;        /* _min/_max/_pos were pushed into the control */
    HDC     _face_dc;           /* [0..1] [owned] the button's face, painted whole off-screen */
    HBITMAP _face_bmp;          /* [0..1] [owned] the bitmap _face_dc selects */
    int     _face_w, _face_h;   /* [valid_if(_face_bmp != NULL)] size of that bitmap */
    unsigned long long _face_stamp;  /* the appearance _face_dc was last painted for */
} UIBarControl;

/* A control bar instance. Its controls live as long as the window they belong to. */
typedef struct UIBar {
    UIBarControl _controls[SLOT_COUNT]; /* one entry per band slot */
    HANDLE    _theme;                   /* [0..1] [owned] the "Button" theme class of the window */
    Window*   _owner_window;            /* [1..1] [const] the window the band sits in */
    WNDPROC   _stock_button_proc;       /* [0..1] the window proc the bar's buttons subclass */
    WNDPROC   _stock_slider_proc;       /* [0..1] the window proc the bar's track bars subclass */
    bool      _volume_muted;            /* mute override over the volume level */
    bool      _seek_dragging;           /* a seek thumb drag is in progress */
    bool      _seek_drag_playing;       /* [valid_if(_seek_dragging)] the play state the drag paused */
    bool      _slider_grab;             /* only while a track bar's grab press is being handed to
                                         * its stock proc: the TB_THUMBTRACK that press reports is
                                         * the position the thumb already held, not a move */
    HFONT     _text_font;               /* [0..1] [owned] the font the time label is lettered in */
    int       _text_font_size;          /* [valid_if(_text_font != NULL)] its device-pixel size */
    char*     _text_font_name;          /* [0..1] [owned] the config ui-font that font was built from */
    HFONT     _zoom_font;               /* [0..1] [owned] the font the zoom level number is lettered in */
    int       _zoom_font_size;          /* [valid_if(_zoom_font != NULL)] its device-pixel size */
    char*     _zoom_font_name;          /* [0..1] [owned] the config ui-font that font was built from */
} UIBar;

/* --------------------------------------------------------------------------
 * Internals shared by the two files of this module: ui_bar.c owns the controls
 * and their layout, ui_bar_paint.c draws their faces.
 * -------------------------------------------------------------------------- */

/* The font the time label is lettered in: config ui-font at the owner's DPI. */
HFONT ui_bar_label_font(UIBar* bar);

/* Width in device pixels of text in that font. */
int   ui_bar_label_text_width(UIBar* bar, const char* text);

/* The font the zoom level number is lettered in: half the config ui-font. */
HFONT ui_bar_zoom_font(UIBar* bar);

/* The glyph box inside a w x h button box; false when it is too small for a
 * glyph. */
bool  ui_bar_glyph_box(const UIBar* bar, int w, int h, int* gx, int* gy, int* gs);

/* The zoom-mode button's face: the glyph of the rule the media on screen is
 * under and, for a custom level, its number to the right of the glyph (no
 * percent sign: the glyph is one). Returns the glyph's icon resource id, or 0
 * when the button is too small for a glyph. `text` gets that number (empty
 * otherwise); (tx,ty,tw,th) is the text box, tw == 0 when no text is drawn. */
int   ui_bar_zoom_mode_boxes(UIBar* bar, int w, int h,
                             char* text, size_t text_cap,
                             int* gx, int* gy, int* gs,
                             int* tx, int* ty, int* tw, int* th);

/* Create the bar's controls in `owner_window`. Idempotent. */
void ui_bar_init(UIBar* bar, Window* owner_window);

/* Release handles, bitmaps and labels and end the instance; the controls go with
 * the window. */
void ui_bar_fini(UIBar* bar);

/* Effective visibility: the config rule (fullscreen has its own) and the media
 * kind. */
bool  ui_bar_is_visible(UIBar* bar);

/* true when the bar runs along a side edge (left/right) rather than top/bottom. */
#ifndef WITHOUT_TESTS
bool  test_ui_bar_is_vertical(UIBar* bar);
#endif // !WITHOUT_TESTS

/* Device px across the bar - the height of a top/bottom bar, the width of a
 * side bar; 0 when the bar is hidden. */
int   ui_bar_thickness(UIBar* bar);

/* The band's box clamped to the client area, and the display area left of it.
 * `band` is empty when there is no bar. */
void  ui_bar_band_rect(UIBar* bar, int client_w, int client_h, RECT* band, RECT* display);

/* true when (x, y) lands on the band. */
bool  ui_bar_band_contains(UIBar* bar, int x, int y, int client_w, int client_h);

/* Called from the composite: decides which controls are shown, positions them
 * inside the band, and reports the band's box and the display area. */
void  ui_bar_composite_band(UIBar* bar, int client_w, int client_h, BarAreas* areas);

void ui_bar_repaint(UIBar* bar);               /* force controls to redraw */

/* true when the layer button's glyph carries the mark of a layer selection that
 * differs from the visibility the file itself gives. */
bool ui_bar_layer_marked(UIBar* bar);

/* The icon resource id of the glyph the play/pause button draws: CMD_ICON_PAUSE
 * while the media on screen runs, CMD_ICON_PLAY when it is stopped. */
int  ui_bar_play_pause_glyph(UIBar* bar);

bool  ui_bar_has_audio(UIBar* bar);          /* true when the media on screen plays sound */

/* A new media item: the seek thumb starts at the first frame. */
void  ui_bar_restart_play_state(UIBar* bar);

/* Play/pause of the media on screen; only animated media is playable. */
bool  ui_bar_playable(UIBar* bar);
bool  ui_bar_playing(UIBar* bar);
bool  ui_bar_toggle_play_pause(UIBar* bar);
bool  ui_bar_set_playing(UIBar* bar, bool playing);

/* Seek and volume, tracked by the bar. A reversed seek range is normalised. */
void ui_bar_set_seek_range(UIBar* bar, int min_pos, int max_pos);
void ui_bar_set_seek(UIBar* bar, int pos);

/* The label beside the seek bar: current time / total, or remaining time /
 * total. The mode is the config's `time-label-mode`; a click on the label
 * switches it. */
void ui_bar_toggle_time_mode(UIBar* bar);

/* Notifications from the seek and volume track bars. The seek bar takes its
 * position from the control: WM_HSCROLL carries the thumb position in 16 bits. */
bool ui_bar_seek_scroll(UIBar* bar, int request);
bool ui_bar_volume_scroll(UIBar* bar, int request, int position);
void ui_bar_set_volume(UIBar* bar, int percent);     /* 0..100: the level, mute aside */
int  ui_bar_volume(UIBar* bar);                      /* the level the slider shows */

/* Percent one Volume up/down action moves the thumb. */
#define UI_BAR_VOLUME_STEP 10

/* Clear space (logical px) between the layer button and the controls that fill
 * the rest of the band. */
#define UI_BAR_LAYER_GAP_LOGICAL 24

int  ui_bar_volume_step(UIBar* bar, int delta_percent);  /* +/- one step, clamped to 0..100 */
int  ui_bar_toggle_mute(UIBar* bar);                     /* the effective volume afterwards */

int  ui_bar_effective_volume(UIBar* bar);          /* 0 while muted, the level otherwise */

HWND  ui_bar_control(UIBar* bar, BarSlot slot);            /* the control of a band slot, or NULL */
Command ui_bar_command_for_id(UIBar* bar, int control_id); /* command of a bar control id */

/* The box the last layout gave a shown control, in client px; false when the
 * control is not in the band. */
bool  ui_bar_control_box(UIBar* bar, BarSlot slot, int* x, int* y, int* w, int* h);

/* WM_DRAWITEM for one of the bar's buttons. */
void  ui_bar_draw_item(UIBar* bar, const DRAWITEMSTRUCT* dis);


#ifndef WITHOUT_TESTS
int  test_ui_bar_seek_position(UIBar* bar);

/* Hold a press on a band button at a client point, exactly as the pointer does:
 * the message goes to the control itself. */
void test_ui_bar_press(UIBar* bar, BarSlot slot, int client_x, int client_y);

/* A middle-button press on a band control, in client coordinates. */
void test_ui_bar_middle_press(UIBar* bar, BarSlot slot, int client_x, int client_y);

/* Mute is an override over the level, not a level of its own. */
bool test_ui_bar_volume_muted(UIBar* bar);

bool  test_ui_bar_control_shown(UIBar* bar, BarSlot slot); /* WS_VISIBLE bit of that control */

bool  test_ui_bar_control_enabled(UIBar* bar, BarSlot slot);    /* true when clicking it does something */

/* Where the last layout put the control (client coords); false when it is not in
 * the band. */
bool  test_ui_bar_control_geometry(UIBar* bar, BarSlot slot, int* x, int* y, int* w, int* h);

/* The glyph box inside a shown control's box (device px); false without a glyph. */
bool  test_ui_bar_control_glyph(UIBar* bar, BarSlot slot, int* gx, int* gy, int* gs);

/* The zoom-mode button's face: its glyph (icon resource id), the number of a
 * custom level beside it, and that number as text. 0 without a glyph. */
int   test_ui_bar_zoom_boxes(UIBar* bar, int* gx, int* gy, int* gs,
                             int* tx, int* ty, int* tw, int* th,
                             char* text, size_t text_cap);
#endif // !WITHOUT_TESTS
#endif
