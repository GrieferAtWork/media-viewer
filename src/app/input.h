#ifndef APP_INPUT_H
#define APP_INPUT_H

#include "definc.h"

#include <windows.h>

#include "gesture.h"    /* Gesture: the pan of a held pointer */

#ifndef APP_WINDOW_FWD
#define APP_WINDOW_FWD
typedef struct Window Window;   /* opaque: the object window.c defines */
#endif /* APP_WINDOW_FWD */

/* --------------------------------------------------------------------------
 * input.c - keyboard/mouse dispatch. Real input and injected self-test input
 * go through the same handlers: tests post genuine window messages. doc/rendering.md.
 * -------------------------------------------------------------------------- */

/* Every action the app can run, whatever triggers it: a key, a bar button, a
 * menu entry or a dialog button. The ids are fixed here from the start so
 * controls, menus and tests can refer to them before their handlers exist;
 * a command whose phase has not arrived yet dispatches nothing beyond its
 * count. Seek and volume thumbs are not commands: a scroll bar reports its
 * position in the message itself, so the value travels through ui_bar_*(). */
typedef enum Command {
    CMD_NONE = 0,

    /* Navigation through the media view-order */
    CMD_PREV,
    CMD_NEXT,

    /* Window */
    CMD_TOGGLE_FULLSCREEN,     /* F11, the bar button, double-click */
    CMD_ENTER_FULLSCREEN,      /* the menu entry: fullscreen only when not in it */
    CMD_EXIT_FULLSCREEN,       /* ESC */
    CMD_RENAME,
    CMD_SHOW_IN_EXPLORER,

    /* View: zoom and pan */
    CMD_ZOOM_CYCLE,
    CMD_ZOOM_AUTO,         /* auto-fit: fit, never below the media's own pixels */
    CMD_ZOOM_FIT,          /* the whole media inside its pane */
    CMD_ZOOM_FILL,         /* the media covers its pane */
    CMD_ZOOM_HUNDRED,      /* the media at its own pixel size */
    CMD_ZOOM_IN,
    CMD_ZOOM_OUT,
    CMD_PAN_LEFT,
    CMD_PAN_RIGHT,
    CMD_PAN_UP,
    CMD_PAN_DOWN,

    /* The layers of the media on screen */
    CMD_LAYERS,              /* the menu entry whose sub-menu lists them */
    CMD_RESET_LAYERS,        /* every layer back to the visibility the file gives */
    CMD_CLOSE_LAYER_MENU,    /* the layer list on screen comes down */

    /* Split screen */
    CMD_AUTO_SEPARATOR,      /* double-click on the separator: place it so the
                              * media pane matches the media's aspect ratio */

    /* Playback */
    CMD_PLAY_PAUSE,          /* flip the run */
    CMD_PLAY,                /* start the run: does nothing while it is running */
    CMD_PAUSE,               /* stop the run: does nothing while it is stopped */
    CMD_PREV_FRAME,          /* step one frame back */
    CMD_NEXT_FRAME,          /* step one frame forward */
    CMD_SEEK_BACK,           /* jump back seek-step-seconds */
    CMD_SEEK_FORWARD,        /* jump forward seek-step-seconds */
    CMD_TIME_LABEL_MODE,     /* the label beside the seek bar: elapsed time or
                              * time left of the run */

    /* Audio (bar and keys, once a video with a stream is on screen) */
    CMD_VOLUME_UP,
    CMD_VOLUME_DOWN,
    CMD_VOLUME_MUTE,

    /* Dialogs: the rename popup and the settings dialog */
    CMD_RENAME_CONFIRM,
    CMD_RENAME_CANCEL,
    CMD_SETTINGS,
    CMD_SETTINGS_CLOSE,

    /* System */
    CMD_OPEN_EXTERNALLY,       /* the error view's "Open Externally" button */
    CMD_RELOAD,                /* the error view's "Retry" button, the menu's
                                * "Reload": the file on screen, read again */
    CMD_COPY_FILENAME,         /* the current file's path onto the clipboard */
    CMD_COPY_REFERENCE,        /* that path quoted, plus the position inside
                                * the file: frame, line or selection */
    CMD_MOVE_TO_TRASH,         /* the unit on screen into the Recycle Bin,
                                * after a confirmation */
    CMD_CLOSE_APP,             /* quit the viewer */
    CMD_ABOUT,                 /* the About window: open it, or close it
                                * when it is already open */
    CMD_OPEN_MENU,             /* the right-click menu, opened from the keyboard
                                * (the "apps"/context-menu key) */

    CMD_COUNT
} Command;

/* ---------------------------------------------------------------- bindings */

/* A trigger that runs a command: a key press (with modifiers) or a mouse
 * gesture. Every command may have several of them; the list itself is stored
 * in the config. */
typedef enum TriggerKind {
    TRIG_NONE = 0,
    TRIG_KEY,
    TRIG_MOUSE
} TriggerKind;

/* A pointer gesture: a completed press of a mouse button, or a finger tap. */
typedef enum MouseGesture {
    GEST_LEFT_CLICK = 0,
    GEST_RIGHT_CLICK,
    GEST_MIDDLE_CLICK,
    GEST_DOUBLE_CLICK,
    GEST_BACK_BUTTON,      /* the mouse "back" button   (XBUTTON1) */
    GEST_FORWARD_BUTTON,   /* the mouse "forward" button (XBUTTON2) */
    GEST_TAP,              /* a finger down and up without leaving a mark */
    GEST_DOUBLE_TAP,       /* the second tap of a pair of taps */
    GEST_COUNT
} MouseGesture;

/* Where a gesture counts: anywhere in the window, on the media (never on the
 * control-bar band, never on the split separator), on the split separator, or on
 * the first or last quarter of the display area, or the middle half of it (the
 * area the two quarters leave over). A point in a specific area also sits in the
 * areas above it in the ladder (the left quarter is on the display, the display is
 * anywhere), so a gesture runs the bindings of the most specific area whose
 * commands can run right now, and the area above it only when none of them can. */
typedef enum TriggerArea {
    AREA_ANY = 0,
    AREA_DISPLAY = 1,
    AREA_SEPARATOR = 2,
    AREA_DISPLAY_LEFT_QUARTER,
    AREA_DISPLAY_RIGHT_QUARTER,
    AREA_DISPLAY_CENTER_HALF,
    AREA_COUNT
} TriggerArea;

/* Modifier masks for a key binding. (winuser.h already uses MOD_* for menu
 * flags, hence the KEY_ prefix.) */
#define KEY_MOD_CTRL  1
#define KEY_MOD_SHIFT 2
#define KEY_MOD_ALT   4

typedef struct Binding {
    int kind;     /* TriggerKind */
    int code;     /* a VK code (TRIG_KEY) or a MouseGesture (TRIG_MOUSE) */
    int mods;     /* [valid_if(kind == TRIG_KEY)] MOD_* mask */
    int area;     /* [valid_if(kind == TRIG_MOUSE)] TriggerArea */
} Binding;

/* ---------------------------------------------------------------- the input state */

/* Everything one window remembers about the keys and the pointer that sent it
 * messages. The object lives inside its window: it comes up with it and goes
 * with it, and is zero-initialised by the window's own construction. The
 * counted state exists only for the self-test suite. */
typedef struct Input {
    bool _button_down;                  /* a left-button press is in progress */
    bool _drag_active;                  /* the pointer moved while that press was held */
    int _drag_x0, _drag_y0;             /* where the press started */
    int _drag_x1, _drag_y1;             /* where the pointer last was during the drag */

    bool _separator_down;               /* a press is dragging the split separator */

    Gesture _drag;                      /* the pan of the held left button, folded as a one-contact gesture */

    bool _middle_zoom;                  /* the middle button is held on the media */
    int _middle_anchor_x;               /* the point that hold started at */
    int _middle_anchor_y;               /* the zoom is held about it */
    int _middle_last_y;                 /* the pointer height the last move used */

#ifndef WITHOUT_TESTS
    unsigned _mod_state;                /* MOD_* mask of the modifier keys held down */
    int _command_counts[CMD_COUNT];     /* per command: how often it ran here */

    int _cursor_x, _cursor_y;           /* last pointer position, client coordinates */
    int _wheel_accum;                   /* total wheel delta the window has seen */

    int _click_count, _drag_count;      /* finished presses, split by whether the pointer moved */
    int _last_click_x, _last_click_y;   /* where the last click landed */
#endif // !WITHOUT_TESTS
} Input;

/* The input state of a window; defined by window.c, where the object is inlined. */
Input* window_input(Window* win);

/* Give the input state of a window the window its gestures belong to. */
void input_init(Input* in, Window* owner_window);
void input_fini(Input* in);

/* --- handlers wired to the window procedure --- */
/* Every handler works on the window whose message loop delivered the event. */
void input_handle_key(Window* win, int vk);            /* WM_KEYDOWN: runs every binding */
void input_handle_key_release(Window* win, int vk);    /* WM_KEYUP: releases a modifier */
bool input_handle_command(Window* win, int control_id, int notification);
bool input_handle_scroll(Window* win, int request, int position, HWND control);
void input_handle_mouse_move(Window* win, int x, int y);
void input_handle_mouse_wheel(Window* win, int x, int y, int delta);
void input_handle_mouse_down(Window* win, int x, int y);
void input_handle_mouse_up(Window* win, int x, int y);

/* The cursor a client-area point shows: the resize cursor of the split screen
 * separator, the vertical zoom arrow while the middle button is held on the
 * media, the four-way pan arrow while a media drag is held down, the window's
 * arrow everywhere else. */
HCURSOR input_cursor_at(Window* win, int x, int y);
void input_handle_double_click(Window* win, int x, int y);
void input_handle_touch_tap(Window* win, int x, int y, bool paired);
/* the tap gesture at the client point, plus the double-tap gesture when this tap
 * is the second of a pair (doc/touchscreen.md) */
void input_handle_right_click(Window* win, int x, int y);          /* the menu, unless it is bound */
void input_handle_middle_click(Window* win, int x, int y);         /* the gesture, and the zoom mode */
void input_handle_middle_release(Window* win, int x, int y);       /* ends the zoom mode */
void input_handle_x_button(Window* win, int x, int y, int button); /* XBUTTON1 / XBUTTON2 */
void input_handle_capture_lost(Window* win);                       /* WM_CAPTURECHANGED: end the drag */

/* The window's client origin moved by (dx,dy) screen pixels while a press is
 * held: a pointer that stayed put now reports new client coordinates, so the
 * press anchors follow the window and the move the system injects for it is
 * not a drag. */
void input_reanchor_press(Window* win, int dx, int dy);

/* true while a middle-button press on this window's media is in progress: the
 * pointer's vertical movement is being read as zoom. */
bool input_middle_zoom_active(Window* win);

void input_execute_command(Window* win, Command cmd);

/* Whether the state on screen can carry a command right now: Prev needs a
 * neighbour, zoom needs media that shows something. A gesture whose bound
 * commands cannot run leaves the gesture unrun, so the binding of the area above
 * it takes over. */
bool input_command_is_possible(Window* win, Command cmd);


#ifndef WITHOUT_TESTS
/* --- programmatic input injection (used by the self-test harness) --- */
void test_input_pump(Window* win);
/* A pointer message aimed at `hwnd`, in that window's client frame: while a
 * different window holds the mouse capture, the message goes to that one. */
void test_ui_post_pointer(Window* win, HWND hwnd, UINT msg, WPARAM wp, LPARAM lp);
/* A touch contact message for `hwnd`, delivered straight to its procedure: the
 * system makes pointer messages itself and refuses a posted one. The queue is
 * pumped afterwards. */
void test_ui_send_pointer(Window* win, HWND hwnd, UINT msg, WPARAM wp, LPARAM lp);
void test_ui_send_key(Window* win, int vk);
void test_ui_send_key_combo(Window* win, int vk, int mods);  /* KEY_MOD_CTRL | KEY_MOD_SHIFT | KEY_MOD_ALT */
bool test_ui_click_button(Window* win, HWND hwnd);           /* false when the control is gone, hidden or disabled */
bool test_ui_control_is_shown(HWND hwnd);                    /* WS_VISIBLE bit of a control */
void test_ui_mouse_move(Window* win, int x, int y);
void test_ui_mouse_wheel(Window* win, int x, int y, int delta);
void test_ui_mouse_click(Window* win, int x, int y);          /* press+release, no movement */
void test_ui_mouse_down(Window* win, int x, int y);           /* held until test_ui_mouse_up() */
void test_ui_mouse_up(Window* win, int x, int y);
void test_ui_mouse_drag(Window* win, int x0, int y0, int x1, int y1);
void test_ui_mouse_double_click(Window* win, int x, int y);
void test_ui_mouse_right_click(Window* win, int x, int y);      /* the context menu, unless bound */
void test_ui_mouse_middle_click(Window* win, int x, int y);
void test_ui_mouse_middle_down(Window* win, int x, int y);   /* held until test_ui_mouse_middle_up() */
void test_ui_mouse_middle_up(Window* win, int x, int y);
void test_ui_mouse_back_click(Window* win, int x, int y);       /* the mouse "back" button */
void test_ui_mouse_forward_click(Window* win, int x, int y);    /* the mouse "forward" button */

/* --- observable state of a window's input --- */
int test_input_command_exec_count(Window* win, Command cmd);
int test_input_cursor_x(Window* win);
int test_input_cursor_y(Window* win);
int test_input_wheel_accum(Window* win);
int test_input_click_count(Window* win);        /* press/release with no movement */
int test_input_drag_count(Window* win);         /* press/release with movement */
int test_input_last_click_x(Window* win);
int test_input_last_click_y(Window* win);
bool test_input_drag_active(Window* win);
bool test_input_separator_drag(Window* win);  /* a press landed on the split separator */
bool test_input_middle_zoom(Window* win);     /* the middle button is held on the media */
int test_input_drag_start_x(Window* win);
int test_input_drag_start_y(Window* win);
int test_input_drag_end_x(Window* win);
int test_input_drag_end_y(Window* win);
int test_input_modifier_state(Window* win);     /* MOD_* mask of the keys held down */
#endif // !WITHOUT_TESTS
#endif
