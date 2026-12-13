#ifndef APP_DIALOG_UI_SETTINGS_H
#define APP_DIALOG_UI_SETTINGS_H

#include "../definc.h"

#include <windows.h>
#include <stdbool.h>
#include "../config.h"      /* Config: the model the dialog stages from */
#include "../application.h" /* Application: the app the dialog belongs to */

/* --------------------------------------------------------------------------
   ui_settings.c - the settings window: a tab strip, one control per config key
   and the "All settings" page that lists every key the app knows about. The
   dialog edits a staged copy of the config; Apply commits it to the live model,
   Save commits and writes the .ini, Cancel throws the stage away. Layout rules:
   doc/rendering.md.
   -------------------------------------------------------------------------- */

/* One settings window per app; the app keeps its HWND. The `SettingsWindow`
   object is the window's user data, private to ui_settings.c and alive as long
   as the window is. */
#ifndef APP_SETTINGS_WINDOW_FWD
#define APP_SETTINGS_WINDOW_FWD
typedef struct SettingsWindow SettingsWindow;
#endif /* APP_SETTINGS_WINDOW_FWD */

/* Posted to the owner window when the settings dialog commits a change, so the
   main window repaints. */
#define WM_SETTINGS_CHANGED (WM_APP + 2)

/* The settings window of `app`: NULL while it is closed. */
SettingsWindow* settings_window_current(Application* app);

/* Build the settings dialog of `app` with `parent` as its owner when there is
   one; `parent` may be NULL: the dialog then stands on its own. Its HWND, NULL
   when creation failed; util_last_error() then holds the reason. The app keeps
   the handle when the dialog is opened through app_settings_open(). */
HWND settings_window_create(Application* app, HWND parent);

/* Destroy the settings window of the given dialog. */
void settings_window_close(SettingsWindow* settings);


#ifndef WITHOUT_TESTS
/* Number of tabs and the id of each one ("general", "colors", ..., "all"). */
int         test_settings_tab_count(const SettingsWindow* s);
const char* test_settings_tab_id(const SettingsWindow* s, int index);

/* The tab control carrying the strip, and selecting one of its tabs. */
HWND        test_settings_tab_control(const SettingsWindow* s);
bool        test_settings_select_tab(SettingsWindow* s, int index);

/* A capture of the whole settings window, child controls included. */
struct Frame* test_settings_capture(const SettingsWindow* s);

/* The active tab index (-1 when the id is unknown). */
int         test_settings_active_tab(const SettingsWindow* s);

/* The keys the active tab lists, in the order the dialog shows them. */
int         test_settings_control_count(const SettingsWindow* s);
const char* test_settings_control_name(const SettingsWindow* s, int index);
HWND        test_settings_control(const SettingsWindow* s, const char* key);

/* Feed a value into the staged copy the way the control would. */
bool        test_settings_set_text(SettingsWindow* s, const char* key, const char* text);
bool        test_settings_set_bool(SettingsWindow* s, const char* key, bool value);
bool        test_settings_set_enum(SettingsWindow* s, const char* key, const char* value);

/* Canonical text of a staged value (heap copy, caller frees) and the number of
   keys whose staged value differs from the applied one. */
char*       test_settings_stage_text(const SettingsWindow* s, const char* key);
int         test_settings_pending(const SettingsWindow* s);

/* Rejected values the dialog still shows. */
int         test_settings_warning_count(const SettingsWindow* s);
const char* test_settings_warning(const SettingsWindow* s, int index);

/* Footer buttons: "apply", "save", "cancel". */
HWND        test_settings_button(const SettingsWindow* s, const char* which);

/* One row's revert (â†º) and reset (âŠ—) buttons, and its trigger chips: NULL when
    the row has none, index < the number of staged triggers. */
HWND        test_settings_revert(const SettingsWindow* s, const char* key);
HWND        test_settings_reset(const SettingsWindow* s, const char* key);
int         test_settings_chip_count(const SettingsWindow* s, const char* key);
HWND        test_settings_chip(const SettingsWindow* s, const char* key, int index);

/* The filter box of the "All settings" page, and the swatch button of a colour
   key - clicking it opens the system color picker. */
HWND        test_settings_filter(const SettingsWindow* s);
HWND        test_settings_swatch_button(const SettingsWindow* s, const char* key);

/* The up-down arrows beside an int key's edit: NULL for every other kind. */
HWND        test_settings_spin(const SettingsWindow* s, const char* key);

/* Vertical scrolling of the panel: the range the scrollbar covers. */
bool        test_settings_scroll(const SettingsWindow* s, int* max, int* pos);

/* Scroll the page until the row of `key` lies inside the page window: a row
   clipped by the page paints nothing. */
bool        test_settings_reveal_row(const SettingsWindow* s, const char* key);

/* The page rectangle and its scroll bar: NULL while the page fits.
    All rectangles are device pixels. */
bool        test_settings_panel_rect(const SettingsWindow* s,
                                     int* x, int* y, int* w, int* h);
HWND        test_settings_scrollbar(const SettingsWindow* s);
bool        test_settings_scrollbar_rect(const SettingsWindow* s,
                                         int* x, int* y, int* w, int* h);
/* The scroll range the page window carries. */
bool        test_settings_scroll_info(const SettingsWindow* s, SCROLLINFO* si);

/* The tab band: its height in device pixels, and the number of rows the strip
    wrapped the tabs into. */
int         test_settings_strip_height(const SettingsWindow* s);
int         test_settings_strip_rows(const SettingsWindow* s);

/* The rectangle of one key's label row, in device pixels. */
bool        test_settings_row_rect(const SettingsWindow* s, const char* key,
                                   int* x, int* y, int* w, int* h);

/* A tab button's rectangle, the label column of a row, a colour swatch, and the
   footer status line - all in device pixels. */
bool        test_settings_tab_rect(const SettingsWindow* s, int index,
                                   int* x, int* y, int* w, int* h);
bool        test_settings_label_rect(const SettingsWindow* s, const char* key,
                                     int* x, int* y, int* w, int* h);
int         test_settings_heading_count(const SettingsWindow* s);
bool        test_settings_heading_rect(const SettingsWindow* s, int index,
                                       int* x, int* y, int* h);
bool        test_settings_swatch_rect(const SettingsWindow* s, const char* key,
                                      int* x, int* y, int* w, int* h);
bool        test_settings_status_rect(const SettingsWindow* s,
                                      int* x, int* y, int* w, int* h);
bool        test_settings_warning_rect(const SettingsWindow* s, int index,
                                       int* x, int* y, int* w, int* h);

/* The colour swatch next to a colour control, RGBA. */
bool        test_settings_swatch(const SettingsWindow* s, const char* key,
                                 int* r, int* g, int* b);
#endif // !WITHOUT_TESTS
#endif
