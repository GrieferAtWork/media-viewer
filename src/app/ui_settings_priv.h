#ifndef APP_UI_SETTINGS_PRIV_H
#define APP_UI_SETTINGS_PRIV_H

#include "ui_settings.h"

#include <windows.h>
#include <commctrl.h>
#include "config.h"
#include "config_bindings.h"
#include "input.h"

/* --------------------------------------------------------------------------
   Shared internals of the settings module: ui_settings.c owns the object, its
   commands and its lifecycle; ui_settings_layout.c builds the pages and their
   controls; ui_settings_paint.c draws the panel and the owner-drawn faces.
   -------------------------------------------------------------------------- */

#define SETTINGS_CLASS L"MediaViewerSettings"
#define SETTINGS_PANEL_CLASS L"MediaViewerSettingsPanel"

/* Tab ids match the `tab` field of the config key table. "all" is the last page. */
#define SETTINGS_TAB_COUNT 12
#define ALL_TAB            (SETTINGS_TAB_COUNT - 1)

typedef struct SettingsTab {
    const char* id;
    const char* label;
} SettingsTab;

extern const SettingsTab g_tabs[SETTINGS_TAB_COUNT];

/* Everything below is in logical (96 dpi) pixels. */
#define SET_CLIENT_W   780
#define SET_CLIENT_H   620
#define SET_PAD        12
#define SET_TAB_H      26
#define SET_ROW_H      24
#define SET_TALL_H     44     /* multiline rows: the menu layout, the view-order list */
#define SET_HEAD_H     20
#define SET_SUB_H      16
#define SET_INDENT     14     /* options sit under their section heading */
#define SET_FOOT_H     36
#define SET_LABEL_W    240
#define SET_SCROLL_W   14
#define SET_WARN_H     14     /* one warning line in the status band            */
#define SET_WARN_GAP   6      /* between the warning lines and the status text  */
#define SET_MAX_WARN   3
#define SET_ICON_W     22     /* the revert / reset-to-default buttons */
#define SET_SWATCH_W   22
#define SET_EDIT_H     20
#define SET_CHIP_GAP   6      /* between two trigger chips                    */
#define SET_BTN_W      90

/* Control ids: one per key, plus the fixed buttons. */
enum {
    SET_ID_CONTROL = 1000,
    SET_ID_REVERT  = 2000,
    SET_ID_RESET   = 3000,
    SET_ID_CHIP    = 4000,
    SET_ID_SWATCH  = 5000,
    SET_ID_FILTER  = 7000,
    SET_ID_APPLY   = 8001,
    SET_ID_SAVE    = 8002,
    SET_ID_CANCEL  = 8003
};

enum { ROW_SECTION = 0, ROW_SUB = 1, ROW_FILTER = 2, ROW_CONTROL = 3 };

typedef struct SettingsRow {
    int key;                          /* index into the key table, -1 for a heading */
    int type;                         /* ROW_*                                      */
    const char* head;                 /* heading text of a ROW_SECTION/ROW_SUB row  */
    int y, h;                         /* panel-relative, device px                  */
    int cx, cy, cw, ch;               /* row rectangle, window coordinates          */
    int px, py, pw, ph;               /* control rectangle, window coordinates      */
    int sx, sy, sw, sh;               /* colour swatch, window coordinates          */
} SettingsRow;

struct SettingsWindow {
    HWND    _hwnd;                          /* [1..1]                                        */
    Window* _owner;                         /* [1..1]                                        */

    Config  _stage;                         /* [valid_if(_stage_ready)] [owned strings]     */
    Config  _opened;                        /* [valid_if(_stage_ready)] [owned strings]     */
    bool    _stage_ready;                   /* [1..1]                                        */

    int     _tab;                           /* [0..SETTINGS_TAB_COUNT-1]                    */
    int     _page_tab;                      /* the tab the controls belong to               */
    bool    _dirty;                         /* [0..1] the layout has work to do             */
    int     _label_extent;                  /* [0..] widest row label of the page, device px*/
    HWND    _tabs;                          /* [1..1] the WC_TABCONTROL carrying the tabs   */
    WNDPROC _tabs_proc;                     /* [1..1] the tab control's message proc        */
    HWND    _panel;                         /* [1..1] the scrollable page: the controls'    */
                                          /* parent, WS_VSCROLL when the page overflows     */
    int     _panel_x, _panel_y;             /* device px: the panel's client origin         */
    int     _bar_w, _bar_dpi;               /* width/dpi the system scroll bar measured at  */
    int     _strip_w, _strip_dpi;           /* width/dpi the strip was last measured at     */
    HWND    _filter;                        /* [1..1] the "All settings" filter edit        */
    char*   _filter_text;                   /* [1..1] [owned]                               */
    char*   _page_filter;                   /* [1..1] [owned] filter the controls were built*/

    SettingsRow* _rows;                     /* [1..1] [owned] [0.._row_count]               */
    int          _row_count;
    int          _row_cap;
    HWND*        _control;                  /* [1..1] [owned] one control per key, hidden   */
    HWND*        _revert;                   /* [1..1] [owned] one per key                   */
    HWND*        _reset;                    /* [1..1] [owned] one per key                   */
    HWND*        _chip;                     /* [1..1] [owned] key * MAX_BINDINGS_PER_COMMAND*/
    HWND*        _swatch;                   /* [1..1] [owned] one per colour key            */
    bool*        _changed;                  /* [1..1] [owned] one per key                   */
    bool*        _default_diff;             /* [1..1] [owned] staged value differs from default */
    int*         _list_w;                   /* [1..1] [owned] dropped-list width per key    */
    int          _pending;                  /* keys whose stage differs from _opened        */

    HWND  _apply, _save, _cancel;           /* [1..1]                                        */
    int   _scroll_pos;                      /* device px                                     */
    bool  _busy;                            /* [1..1] layout is running: control text        */
                                          /* changes reach WM_COMMAND re-entrantly         */
    bool  _echo;                           /* [0..1] a control is being written with staged */
                                          /* text: its EN_CHANGE is not a user attempt      */
    int   _content_h, _panel_top, _panel_h, _panel_w; /* device px                                     */
    int   _pad, _tab_h, _foot_h, _indent;    /* device px                                     */
    int   _seen_tab_h, _seen_foot_h;         /* [0..] band geometry the last repaint covered*/
    int   _seen_panel_top, _seen_panel_h;    /* [0..] page geometry the last repaint covered*/
    int   _seen_pending;                     /* [0..] status the last repaint showed        */
    int   _seen_w, _seen_h;                  /* [0..] client size the last layout used      */
    int   _seen_label_w;                     /* [0..] label column the last layout used     */
    int   _seen_scroll;                      /* [0..] page offset the last layout placed at */
    int   _prev_scroll;                      /* [0..] page offset the controls are placed for */

    HFONT  _head_font, _label_font, _small_font, _mono_font, _italic_font;  /* [1..1] */
    HBRUSH _bg_brush, _band_brush, _ink_brush;   /* [1..1]                                        */

    ConfigWarnings _warnings;               /* rejected values of this dialog               */
};

/* ---------------------------------------------------------------- shared helpers */

int  settings_smaller(int a, int b);
int  settings_larger(int a, int b);
int  settings_tab_index(const char* id);
bool settings_contains_ci(const char* haystack, const char* needle);
char* settings_window_text_utf8(HWND h);
void settings_set_control_text(SettingsWindow* s, HWND h, const char* utf8);

void settings_make_fonts(SettingsWindow* s);
void settings_make_brushes(SettingsWindow* s);

void settings_update_changed(SettingsWindow* s);
bool settings_accept(SettingsWindow* s, const ConfigKey* key, const char* text);
void settings_refresh_control(SettingsWindow* s, int key_index);
LRESULT settings_command(SettingsWindow* s, WPARAM wp, LPARAM lp);
void settings_set_scroll(SettingsWindow* s, int pos);
int  settings_wheel_notches(WPARAM wp);

bool settings_panel_register(void);
LRESULT CALLBACK settings_panel_proc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp);
bool settings_panel_bar_rect(const SettingsWindow* s, int* x, int* y, int* w, int* h);
int  settings_panel_bar_width(SettingsWindow* s);
void settings_paint_panel(SettingsWindow* s, HDC dc, const RECT* area);

void settings_layout(SettingsWindow* s);
void settings_shift_page(SettingsWindow* s);
SettingsRow* settings_find_row(SettingsWindow* s, int key_index);
void settings_build_chips(SettingsWindow* s, int key_index, SettingsRow* row);

bool settings_hex_to_rgb(const char* hex, int* r, int* g, int* b);

void settings_draw_text(HDC dc, const char* utf8, RECT r, HFONT font, COLORREF color);
void settings_paint(SettingsWindow* s, HDC dc);
void settings_draw_item(SettingsWindow* s, const DRAWITEMSTRUCT* dis);

#endif
