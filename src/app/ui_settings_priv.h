#ifndef APP_UI_SETTINGS_PRIV_H
#define APP_UI_SETTINGS_PRIV_H

#include "ui_settings.h"

#include <windows.h>
#include <commctrl.h>
#include "config.h"
#include "config_bindings.h"
#include "input.h"

/* --------------------------------------------------------------------------
   Shared internals of the settings module.

   ui_settings.c       - the object: window creation, message handling, staging.
   ui_settings_page.c  - the rows of the current page and the placement of the
                         controls that belong to it.
   ui_settings_panel.c - the page window: its class, its painting, its scroll bar.
   ui_settings_paint.c - the footer band window and the owner-drawn faces.

   Every control of every config key is created once, in WM_CREATE. A layout
   pass only measures the bands and moves the controls of the current page; it
   never creates or destroys a window.
   -------------------------------------------------------------------------- */

#define SETTINGS_CLASS L"MediaViewerSettings"
#define SETTINGS_PANEL_CLASS L"MediaViewerSettingsPanel"
#define SETTINGS_FOOT_CLASS L"MediaViewerSettingsFoot"

/* Tab ids match the `tab` field of the config key table; "all" is the last page. */
#define SETTINGS_TAB_COUNT 12
#define ALL_TAB            (SETTINGS_TAB_COUNT - 1)

typedef struct SettingsTab {
    const char* id;
    const char* label;
} SettingsTab;

extern const SettingsTab g_tabs[SETTINGS_TAB_COUNT];

/* Every size below is in logical (96 dpi) pixels. */
#define SET_CLIENT_W   780
#define SET_CLIENT_H   620
#define SET_PAD        12
#define SET_TAB_H      26
#define SET_ROW_H      24
#define SET_TALL_H     44     /* multiline rows: the menu layout, the view-order list */
#define SET_HEAD_H     20
#define SET_SUB_H      16
#define SET_INDENT     14     /* options sit under their section heading            */
#define SET_FOOT_H     36
#define SET_WARN_H     14     /* one warning line in the status band                */
#define SET_WARN_GAP   6      /* between the warning lines and the status text      */
#define SET_MAX_WARN   3
#define SET_ICON_W     22     /* the revert / reset-to-default buttons              */
#define SET_SWATCH_W   22
#define SET_EDIT_H     20
#define SET_EDIT_MIN_W 20     /* the narrowest a control may become                 */
#define SET_CHIP_GAP   6      /* between two trigger chips                          */
#define SET_BTN_W      90
#define SET_BTN_H      24

/* Control ids. A key's windows are numbered by its index in the key table. */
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

/* One row of the page. `y` is the offset inside the page content: on screen it
   sits at `y - scroll position`, in page client pixels. */
typedef struct SettingsRow {
    int key;              /* index in the key table; -1 for a heading or the filter row */
    int type;             /* ROW_*                                                     */
    const char* head;     /* heading text of a ROW_SECTION / ROW_SUB row               */
    int y;                /* offset inside the page content, device px                 */
    int h;                /* [1..] row height, device px                               */
    int x;                /* control column start, page client px                      */
    int w;                /* [1..] control width, page client px                       */
} SettingsRow;

/* The windows of one config key. They exist for the whole lifetime of the
   dialog; a page shows the ones of the keys it lists and hides the rest. */
typedef struct SettingsControl {
    HWND value;   /* [1..1] checkbox, dropdown, font button or edit */
    HWND swatch;  /* [0..1] colour preview: only a CFG_COLOUR key has one */
    HWND revert;  /* [1..1] restore the applied value                       */
    HWND reset;   /* [1..1] restore the default                             */
    HWND chip[MAX_BINDINGS_PER_COMMAND]; /* [0..1] one per trigger: only a binding key has them */
    int chip_count;   /* number of shown chips, 0..MAX_BINDINGS_PER_COMMAND */
    int chip_w[MAX_BINDINGS_PER_COMMAND]; /* width of each shown chip, device px */
    bool on_page;     /* the key is listed on the page being built           */
    bool changed;     /* the staged value differs from the applied one       */
    bool off_default; /* the staged value differs from the default           */
} SettingsControl;

struct SettingsWindow {
    HWND    _hwnd;                 /* [1..1]                                     */

    Config  _stage;                /* [valid_if(_stage_ready)] [owned strings]   */
    bool    _stage_ready;          /* [1..1]                                     */

    int     _tab;                  /* [0..SETTINGS_TAB_COUNT-1] the page in view  */
    int     _scroll_pos;           /* page content px                            */
    int     _pending;              /* keys whose staged value differs from the applied one */
    bool    _dirty;                /* the layout has work to do                   */

    SettingsControl* _ctl;         /* [1..1] [owned] [0..config_key_count]        */
    SettingsRow*     _rows;        /* [1..1] [owned] [0.._row_count]              */
    int              _row_count;
    int              _row_cap;

    HWND    _tabs;                 /* [1..1] the WC_TABCONTROL                    */
    WNDPROC _tabs_proc;            /* [1..1] its original message procedure       */
    HWND    _panel;                /* [1..1] the page window: parent of every row control */
    HWND    _filter;               /* [1..1] the "All settings" filter box        */
    HWND    _foot;                 /* [1..1] the status band window          */
    HWND    _apply, _save, _cancel;/* [1..1] children of _foot               */

    int     _pad, _tab_h, _foot_h, _indent;   /* device px                        */
    int     _panel_w, _panel_h, _panel_top;   /* device px: the content column     */
    int     _content_h;                      /* height of the page content         */
    int     _label_w;                        /* widest label on the page           */
    int     _strip_w, _strip_dpi;            /* size the tab strip was measured at  */
    int     _bar_w;                          /* width of the page's scroll bar, 0 = none */

    HFONT  _head_font, _label_font, _small_font, _mono_font, _italic_font; /* [1..1] */
    HBRUSH _bg_brush, _band_brush, _ink_brush;                             /* [1..1] */

    ConfigWarnings _warnings;               /* rejected values of this dialog        */
};

/* ---------------------------------------------------------------- shared helpers */

int   settings_smaller(int a, int b);
int   settings_larger(int a, int b);
int   settings_tab_index(const char* id);
bool  settings_contains_ci(const char* haystack, const char* needle);
char* settings_window_text_utf8(HWND h);
void  settings_set_control_text(SettingsWindow* s, HWND h, const char* utf8);

void  settings_make_fonts(SettingsWindow* s);
void  settings_make_brushes(SettingsWindow* s);

bool  settings_accept(SettingsWindow* s, const ConfigKey* key, const char* text);
void  settings_refresh_control(SettingsWindow* s, int key_index);
void  settings_sync_values(SettingsWindow* s);
LRESULT settings_command(SettingsWindow* s, WPARAM wp, LPARAM lp);

void  settings_layout(SettingsWindow* s);
void  settings_set_scroll(SettingsWindow* s, int pos);
int   settings_wheel_notches(WPARAM wp);
bool  settings_key_on_page(const SettingsWindow* s, int key_index);

bool  settings_panel_register(void);
LRESULT CALLBACK settings_panel_proc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp);
bool  settings_panel_bar_rect(const SettingsWindow* s, int* x, int* y, int* w, int* h);
int   settings_panel_bar_width(SettingsWindow* s);
void  settings_paint_panel(SettingsWindow* s, HDC dc, const RECT* area);

bool  settings_hex_to_rgb(const char* hex, int* r, int* g, int* b);
void  settings_draw_text(HDC dc, const char* utf8, RECT r, HFONT font, COLORREF color);

bool  settings_foot_register(void);
LRESULT CALLBACK settings_foot_proc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp);
void  settings_foot_paint(SettingsWindow* s, HDC dc);
void  settings_draw_item(SettingsWindow* s, const DRAWITEMSTRUCT* dis);

#endif
