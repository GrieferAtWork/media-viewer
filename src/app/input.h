#ifndef APP_INPUT_H
#define APP_INPUT_H

#include "definc.h"
//

#include <windows.h>

/* --------------------------------------------------------------------------
   input.c - keyboard/mouse dispatch.

   Real input and self-test injected input go through exactly the same
   handlers: tests call ui_send_key()/ui_click_button()/ui_mouse_*(), which
   post genuine window messages and pump them.
   -------------------------------------------------------------------------- */

/* Every action the app can run, whatever triggers it: a key, a bar button, a
   menu entry or a dialog button. The ids are fixed here from the start so
   controls, menus and tests can refer to them before their handlers exist;
   a command whose phase has not arrived yet dispatches nothing beyond its
   count. Seek and volume thumbs are not commands: a scroll bar reports its
   position in the message itself, so the value travels through ui_bar_*(). */
typedef enum Command {
    CMD_NONE = 0,

    /* Navigation through the media view-order */
    CMD_PREV,
    CMD_NEXT,

    /* Window */
    CMD_TOGGLE_FULLSCREEN,     /* F11, the bar button, double-click */
    CMD_EXIT_FULLSCREEN,       /* ESC */
    CMD_RENAME,
    CMD_SHOW_IN_EXPLORER,

    /* View: zoom and pan */
    CMD_ZOOM_CYCLE,
    CMD_ZOOM_IN,
    CMD_ZOOM_OUT,
    CMD_PAN_LEFT,
    CMD_PAN_RIGHT,
    CMD_PAN_UP,
    CMD_PAN_DOWN,

    /* Playback */
    CMD_PLAY_PAUSE,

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

    CMD_COUNT
} Command;

/* --- handlers wired to the window procedure --- */
void input_handle_key(int vk);
int  input_handle_command(int control_id, int notification);
void input_handle_mouse_move(int x, int y);
void input_handle_mouse_wheel(int x, int y, int delta);
void input_handle_mouse_down(int x, int y);
void input_handle_mouse_up(int x, int y);
void input_handle_double_click(int x, int y);
void input_handle_right_click(int x, int y);   /* opens the context menu        */
void input_handle_capture_lost(void);   /* WM_CAPTURECHANGED: end the drag      */

void input_execute_command(Command cmd);
void input_shutdown(void);

/* --- programmatic input injection (used by the self-test harness) --- */
void input_pump(void);
void ui_send_key(int vk);
int  ui_click_button(const char* id);      /* 0 when the control is gone or hidden */
HWND ui_control_by_id(const char* id);
int  ui_control_is_shown(const char* id);   /* WS_VISIBLE bit of a registered control */
void ui_mouse_move(int x, int y);
void ui_mouse_wheel(int x, int y, int delta);
void ui_mouse_click(int x, int y);          /* press+release, no movement */
void ui_mouse_down(int x, int y);           /* held until ui_mouse_up()   */
void ui_mouse_up(int x, int y);
void ui_mouse_drag(int x0, int y0, int x1, int y1);
void ui_mouse_double_click(int x, int y);
void ui_mouse_right_click(int x, int y);      /* opens the context menu         */

/* Numeric ids handed to CreateWindowEx as a control's hMenu, and reported back
   in WM_COMMAND's LOWORD. Reserve before creating the control. */
int  ui_control_alloc_id(const char* id);
void ui_register_control(const char* id, HWND hwnd, int control_id, int command);

/* Detaches the HWND of a control whose window has been destroyed, keeping its
   id registered. A control with no handle can no longer be clicked. */
void ui_forget_control(const char* id);

/* The command a click on this control would run: CMD_NONE for a control the
   bar has hidden or disabled. */
int ui_control_command(const char* id);

/* --- observable state --- */
int input_command_exec_count(int cmd);
int input_last_command(void);
int input_cursor_x(void);
int input_cursor_y(void);
int input_wheel_accum(void);
int input_click_count(void);        /* press/release with no movement */
int input_drag_count(void);         /* press/release with movement */
int input_last_click_x(void);
int input_last_click_y(void);
int input_drag_active(void);
int input_drag_start_x(void);
int input_drag_start_y(void);
int input_drag_end_x(void);
int input_drag_end_y(void);

/* vk -> command, using the documented defaults (config overrides in Phase 1) */
int input_binding_for_key(int vk);

#endif
