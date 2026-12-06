#include "input.h"

#include <string.h>
#include "window.h"
#include "stubs.h"

/* ---------------------------------------------------------------- bindings */

typedef struct KeyBinding { int vk; Command cmd; } KeyBinding;

static const KeyBinding g_default_bindings[] = {
    { VK_LEFT,         CMD_PREV },
    { VK_RIGHT,        CMD_NEXT },
    { VK_F11,          CMD_FULLSCREEN },
    { VK_ESCAPE,       CMD_EXIT_FULLSCREEN },
    { VK_F2,           CMD_RENAME },
    { 'L',             CMD_SHOW_IN_EXPLORER },
    { 'O',             CMD_ZOOM_CYCLE },
    { VK_OEM_PLUS,     CMD_ZOOM_IN },
    { VK_OEM_MINUS,    CMD_ZOOM_OUT },
    { 'W',             CMD_PAN_UP },
    { 'A',             CMD_PAN_LEFT },
    { 'S',             CMD_PAN_DOWN },
    { 'D',             CMD_PAN_RIGHT },
};

int input_binding_for_key(int vk)
{
    for (size_t i = 0; i < sizeof(g_default_bindings) / sizeof(g_default_bindings[0]); ++i)
        if (g_default_bindings[i].vk == vk) return (int)g_default_bindings[i].cmd;
    return CMD_NONE;
}

/* ------------------------------------------------------------ observable */

static int g_command_counts[CMD_COUNT];
static int g_last_command = CMD_NONE;
static int g_cursor_x = 0, g_cursor_y = 0;
static int g_wheel_accum = 0;
static int g_drag_active = 0;
static int g_drag_x0 = 0, g_drag_y0 = 0, g_drag_x1 = 0, g_drag_y1 = 0;

int input_command_exec_count(int cmd)
{
    if (cmd < 0 || cmd >= CMD_COUNT) return 0;
    return g_command_counts[cmd];
}

int input_last_command(void)  { return g_last_command; }
int input_cursor_x(void)     { return g_cursor_x; }
int input_cursor_y(void)     { return g_cursor_y; }
int input_wheel_accum(void)  { return g_wheel_accum; }
int input_drag_active(void)  { return g_drag_active; }
int input_drag_start_x(void) { return g_drag_x0; }
int input_drag_start_y(void) { return g_drag_y0; }
int input_drag_end_x(void)   { return g_drag_x1; }
int input_drag_end_y(void)   { return g_drag_y1; }

/* ------------------------------------------------------------- dispatch */

void input_execute_command(Command cmd)
{
    if (cmd == CMD_NONE) return;

    g_last_command = (int)cmd;
    g_command_counts[(int)cmd]++;

    switch (cmd) {
        case CMD_FULLSCREEN:        window_set_fullscreen(1); break;
        case CMD_EXIT_FULLSCREEN:   window_set_fullscreen(0); break;
        case CMD_SHOW_IN_EXPLORER:  show_in_explorer(NULL);   break;
        default:
            /* Prev/next/zoom/pan/rename are implemented in later phases; the
               command counter already proves the dispatch path works. */
            break;
    }
}

void input_handle_key(int vk)
{
    input_execute_command((Command)input_binding_for_key(vk));
}

void input_handle_mouse_move(int x, int y)
{
    g_cursor_x = x;
    g_cursor_y = y;
    if (g_drag_active) {
        g_drag_x1 = x;
        g_drag_y1 = y;
    }
}

void input_handle_mouse_wheel(int x, int y, int delta)
{
    g_cursor_x = x;
    g_cursor_y = y;
    g_wheel_accum += delta;
}

void input_handle_mouse_down(int x, int y)
{
    g_drag_active = 1;
    g_drag_x0 = g_drag_x1 = x;
    g_drag_y0 = g_drag_y1 = y;
}

void input_handle_mouse_up(int x, int y)
{
    g_drag_active = 0;
    g_drag_x1 = x;
    g_drag_y1 = y;
}

/* ------------------------------------------------------- control registry */

typedef struct Control {
    char id[32];
    HWND hwnd;
    int  control_id;   /* the value the BUTTON reports in WM_COMMAND */
    int  command;
} Control;

static Control g_controls[64];
static int     g_control_count = 0;

/* A control's numeric id is what WM_COMMAND carries, so it must be allocated
   before the BUTTON is created (it is passed as the button's hMenu). */
int ui_control_alloc_id(const char* id)
{
    if (g_control_count >= (int)sizeof(g_controls)) return 0;
    return g_control_count + 1;
}

void ui_register_control(const char* id, HWND hwnd, int control_id, int command)
{
    if (!id || !hwnd) return;
    for (int i = 0; i < g_control_count; ++i) {
        if (strcmp(g_controls[i].id, id) == 0) {
            g_controls[i].hwnd      = hwnd;
            g_controls[i].control_id = control_id;
            g_controls[i].command   = command;
            return;
        }
    }
    if (g_control_count >= (int)sizeof(g_controls)) return;
    strncpy(g_controls[g_control_count].id, id, sizeof(g_controls[0].id) - 1);
    g_controls[g_control_count].hwnd      = hwnd;
    g_controls[g_control_count].control_id = control_id;
    g_controls[g_control_count].command   = command;
    g_control_count++;
}

int input_handle_command(int control_id, int notification)
{
    if (notification != BN_CLICKED) return 0;
    for (int i = 0; i < g_control_count; ++i) {
        if (g_controls[i].control_id == control_id) {
            input_execute_command((Command)g_controls[i].command);
            return 1;
        }
    }
    return 0;
}

HWND ui_control_by_id(const char* id)
{
    if (!id) return NULL;
    for (int i = 0; i < g_control_count; ++i)
        if (strcmp(g_controls[i].id, id) == 0) return g_controls[i].hwnd;
    return NULL;
}

/* ------------------------------------------------------- input injection */

void input_pump(void)
{
    MSG msg;
    while (PeekMessageW(&msg, NULL, 0, 0, PM_REMOVE)) {
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }
}

void ui_send_key(int vk)
{
    HWND hwnd = window_handle();
    if (!hwnd) return;
    PostMessageW(hwnd, WM_KEYDOWN, (WPARAM)vk, 0);
    PostMessageW(hwnd, WM_KEYUP,   (WPARAM)vk, 0);
    input_pump();
}

int ui_click_button(const char* id)
{
    HWND btn = ui_control_by_id(id);
    if (!btn) return 0;
    SendMessageW(btn, BM_CLICK, 0, 0);
    input_pump();
    return 1;
}

void ui_mouse_move(int x, int y)
{
    HWND hwnd = window_handle();
    if (!hwnd) return;
    PostMessageW(hwnd, WM_MOUSEMOVE, 0, MAKELONG(x, y));
    input_pump();
}

void ui_mouse_wheel(int x, int y, int delta)
{
    HWND hwnd = window_handle();
    if (!hwnd) return;
    PostMessageW(hwnd, WM_MOUSEWHEEL, (WPARAM)(delta << 16), MAKELONG(x, y));
    input_pump();
}

void ui_mouse_drag(int x0, int y0, int x1, int y1)
{
    HWND hwnd = window_handle();
    if (!hwnd) return;
    PostMessageW(hwnd, WM_LBUTTONDOWN, 0, MAKELONG(x0, y0));
    PostMessageW(hwnd, WM_MOUSEMOVE,   0, MAKELONG((x0 + x1) / 2, (y0 + y1) / 2));
    PostMessageW(hwnd, WM_MOUSEMOVE,   0, MAKELONG(x1, y1));
    PostMessageW(hwnd, WM_LBUTTONUP,   0, MAKELONG(x1, y1));
    input_pump();
}
