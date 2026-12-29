#include "../application_windows.h"
#include "../definc.h"

#include "ui_rename.h"

#include <string.h>

#include "../window.h"
#include "../render.h"
#include "../split.h"
#include "../vieworder.h"
#include "../config.h"
#include "../icons.h"
#include "../input.h"
#include "../stubs.h"
#include "../util.h"

/* --------------------------------------------------------------------------
 * ui_rename.c - the rename popup: one edit box holding the name of the unit
 * under the cursor, Confirm and Cancel. A paired unit is renamed as a whole:
 * both files take the typed stem and keep their own extension, so Confirm is
 * disabled while the typed extension differs from the media file's. Renaming
 * moves the file, re-points the view-order entry and puts the unit back on the
 * pipeline. Geometry and colours: doc/rendering.md.
 * -------------------------------------------------------------------------- */

static const wchar_t RENAME_CLASS[] = L"MediaViewerRenameDialog";

/* Every size below is in logical (96 dpi) pixels. */
#define RENAME_CLIENT_W 420
#define RENAME_CLIENT_H 170
#define RENAME_PAD      14
#define RENAME_HEAD_H   22
#define RENAME_EDIT_H   22
#define RENAME_BTN_W    92
#define RENAME_BTN_H    26
#define RENAME_ERR_H    18
#define RENAME_GAP      10

enum { RENAME_ID_FIELD = 1, RENAME_ID_CONFIRM = 2, RENAME_ID_CANCEL = 3 };

struct RenameDialog {
    HWND    _hwnd;             /* [1..1] the popup */
    Window* _owner;            /* [1..1] [const] the window whose unit is renamed */
    HWND    _field;            /* [1..1] [owned] the name edit */
    HWND    _confirm;          /* [1..1] [owned] */
    HWND    _cancel;           /* [1..1] [owned] */
    WNDPROC _field_proc;       /* [1..1] _field's original message procedure */
    char*   _a;                /* [1..1] [owned] the unit's media file */
    char*   _b;                /* [0..1] [owned] its description file, NULL without one */
    char*   _error;            /* [0..1] [owned] why the last Confirm was refused */

    HFONT   _head_font;        /* [0..1] [owned] */
    HFONT   _text_font;        /* [0..1] [owned] */
    HBRUSH  _bg_brush;         /* [0..1] [owned] */
    HBRUSH  _control_brush;    /* [0..1] [owned] the face of the edit and the buttons */

    int     _pad, _head_h, _edit_h, _btn_w, _btn_h, _err_h, _gap;   /* device px */
    int     _head_w;           /* heading width, device px */
    int     _btn_y;            /* top edge of the button row, device px */
};

/* ------------------------------------------------------------ small helpers */

static void rename_dialog_free(RenameDialog* r);

static RenameDialog* rename_object(HWND hwnd)
{
    if (!hwnd) return NULL;
    return (RenameDialog*)app_GetWindowLongPtrW(mainthread_try_getapp(), hwnd, GWLP_USERDATA);
}

static int rename_smaller(int a, int b) { return a < b ? a : b; }
static int rename_larger(int a, int b)  { return a > b ? a : b; }

/* The extension of a file name, without the dot; "" when it has none. */
static const char* name_extension(const char* name)
{
    const char* dot = strrchr(name, '.');
    return dot ? dot + 1 : "";
}

static bool same_extension(const char* a, const char* b)
{
    return _stricmp(name_extension(a), name_extension(b)) == 0;
}

static wchar_t* wide_of(const char* utf8)
{
    return wide_from_utf8(utf8 ? utf8 : "");
}

static char* window_text_utf8(Application* app, HWND h)
{
    SetLastError(0);
    int len = app_GetWindowTextLengthW(app, h);
    gle_warnif(!len);

    wchar_t* wide = (wchar_t*)calloc((size_t)(len + 1), sizeof(wchar_t));
    if (!wide) return NULL;
    gle_warnif(!app_GetWindowTextW(app, h, wide, len + 1));
    char* utf8 = heap_dup_w(wide);
    free(wide);
    return utf8;
}

#ifndef WITHOUT_TESTS
static void rename_set_text(RenameDialog* r, HWND h, const char* utf8)
{
    wchar_t* wide = wide_of(utf8);
    if (!wide) return;
    gle_warnif(!app_SetWindowTextW(window_app(r->_owner), h, wide));
    free(wide);
}
#endif // !WITHOUT_TESTS

/* ------------------------------------------------------------ fonts, brushes */

static void rename_make_fonts(RenameDialog* r)
{
    const Config* c = window_config(r->_owner);
    UINT dpi = app_GetDpiForWindow(window_app(r->_owner), r->_hwnd);

    if (r->_head_font)  gle_warnif(!DeleteObject(r->_head_font));
    if (r->_text_font)  gle_warnif(!DeleteObject(r->_text_font));

    LOGFONTW lf;
    memset(&lf, 0, sizeof(lf));
    lf.lfHeight = -MulDiv(c->ui_font_size, (int)dpi, 96);
    wchar_t* face = wide_from_utf8(c->ui_font_name ? c->ui_font_name : "Segoe UI");
    if (face) {
        lstrcpynW(lf.lfFaceName, face, LF_FACESIZE);
        free(face);
    }

    r->_head_font  = CreateFontIndirectW(&lf);
    lf.lfHeight    = -MulDiv(rename_larger(8, c->ui_font_size - 2), (int)dpi, 96);
    r->_text_font  = CreateFontIndirectW(&lf);
    gle_warnif(!r->_head_font);
    gle_warnif(!r->_text_font);

    app_SendMessageW(window_app(r->_owner), r->_field,  WM_SETFONT, (WPARAM)r->_head_font, TRUE);
    app_SendMessageW(window_app(r->_owner), r->_confirm, WM_SETFONT, (WPARAM)r->_head_font, TRUE);
    app_SendMessageW(window_app(r->_owner), r->_cancel,  WM_SETFONT, (WPARAM)r->_head_font, TRUE);
}

static void rename_make_brushes(RenameDialog* r)
{
    const Config* c = window_config(r->_owner);

    if (r->_bg_brush)       gle_warnif(!DeleteObject(r->_bg_brush));
    if (r->_control_brush)  gle_warnif(!DeleteObject(r->_control_brush));

    r->_bg_brush      = CreateSolidBrush(RGB(color_bgr_getr(c->display_bg),
                                             color_bgr_getg(c->display_bg),
                                             color_bgr_getb(c->display_bg)));
    r->_control_brush = CreateSolidBrush(RGB(color_bgr_getr(c->bar_bg),
                                             color_bgr_getg(c->bar_bg),
                                             color_bgr_getb(c->bar_bg)));
    gle_warnif(!r->_bg_brush);
    gle_warnif(!r->_control_brush);
}

/* The two buttons: the bar face brightened, dimmed when the button is disabled. */
static void rename_draw_item(const RenameDialog* r, const DRAWITEMSTRUCT* item)
{
    app_assert(r != NULL);
    app_assert(item != NULL);

    const Config* c = window_config(r->_owner);
    HDC dc = item->hDC;
    bool disabled = (item->itemState & ODS_DISABLED) != 0;

    COLORREF fill = disabled ? RGB(color_bgr_getr(c->bar_bg),
                                   color_bgr_getg(c->bar_bg),
                                   color_bgr_getb(c->bar_bg))
                             : RGB(rename_smaller(255, color_bgr_getr(c->bar_bg) + 40),
                                   rename_smaller(255, color_bgr_getg(c->bar_bg) + 40),
                                   rename_smaller(255, color_bgr_getb(c->bar_bg) + 40));
    COLORREF ink  = disabled ? RGB(color_bgr_getr(c->text_fg) / 2,
                                   color_bgr_getg(c->text_fg) / 2,
                                   color_bgr_getb(c->text_fg) / 2)
                             : RGB(color_bgr_getr(c->text_fg),
                                   color_bgr_getg(c->text_fg),
                                   color_bgr_getb(c->text_fg));

    HBRUSH brush = CreateSolidBrush(fill);
    if (brush) {
        gle_warnif(!FillRect(dc, &item->rcItem, brush));
        gle_warnif(!DeleteObject(brush));
    }

    const wchar_t* text = (item->CtlID == (UINT)RENAME_ID_CONFIRM) ? L"Confirm" : L"Cancel";
    gle_warnif(SetTextColor(dc, ink) == CLR_INVALID);
    gle_warnif(!SetBkMode(dc, TRANSPARENT));
    gle_warnif(SelectObject(dc, r->_head_font) == HGDI_ERROR);
    RECT face = item->rcItem;
    gle_warnif(!DrawTextW(dc, text, -1, &face, DT_CENTER | DT_VCENTER | DT_SINGLELINE));
}

/* ---------------------------------------------------------------- layout */

static void rename_layout(RenameDialog* r)
{
    app_assert(r != NULL);

    RECT client;
    if (!app_GetClientRect(window_app(r->_owner), r->_hwnd, &client)) return;
    int w = client.right - client.left;
    int h = client.bottom - client.top;
    if (w < 1 || h < 1) return;

    UINT dpi = app_GetDpiForWindow(window_app(r->_owner), r->_hwnd);
    r->_pad     = dpi_scale(RENAME_PAD, dpi);
    r->_head_h  = dpi_scale(RENAME_HEAD_H, dpi);
    r->_edit_h  = dpi_scale(RENAME_EDIT_H, dpi);
    r->_btn_w   = dpi_scale(RENAME_BTN_W, dpi);
    r->_btn_h   = dpi_scale(RENAME_BTN_H, dpi);
    r->_err_h   = dpi_scale(RENAME_ERR_H, dpi);
    r->_gap     = dpi_scale(RENAME_GAP, dpi);

    int content_w = rename_larger(1, w - 2 * r->_pad);
    r->_head_w    = content_w;

    int field_y = r->_pad + r->_head_h + r->_gap;
    r->_btn_y     = field_y + r->_edit_h + r->_gap;

    gle_warnif(!app_MoveWindow(window_app(r->_owner), r->_field,  r->_pad, field_y, content_w, r->_edit_h, TRUE));
    gle_warnif(!app_MoveWindow(window_app(r->_owner), r->_confirm, r->_pad, r->_btn_y, r->_btn_w, r->_btn_h, TRUE));
    gle_warnif(!app_MoveWindow(window_app(r->_owner), r->_cancel,  rename_smaller(r->_pad + r->_btn_w + r->_gap,
                                                       w - r->_pad - r->_btn_w),
                           r->_btn_y, r->_btn_w, r->_btn_h, TRUE));
}

static void rename_paint(RenameDialog* r, HDC dc)
{
    RECT client;
    if (!app_GetClientRect(window_app(r->_owner), r->_hwnd, &client)) return;

    const Config* c = window_config(r->_owner);
    gle_warnif(!FillRect(dc, &client, r->_bg_brush));

    COLORREF ink = RGB(color_bgr_getr(c->text_fg), color_bgr_getg(c->text_fg), color_bgr_getb(c->text_fg));
    gle_warnif(SetTextColor(dc, ink) == CLR_INVALID);
    gle_warnif(!SetBkMode(dc, TRANSPARENT));

    RECT head = { r->_pad, r->_pad, r->_pad + r->_head_w, r->_pad + r->_head_h };
    gle_warnif(SelectObject(dc, r->_head_font) == HGDI_ERROR);
    gle_warnif(!DrawTextW(dc, L"Rename", -1, &head, DT_LEFT | DT_TOP));

    if (r->_error && r->_error[0]) {
        RECT line = { r->_pad, r->_btn_y + r->_btn_h + r->_gap,
                      r->_pad + r->_head_w, r->_btn_y + r->_btn_h + r->_gap + r->_err_h };
        wchar_t* wide = wide_of(r->_error);
        if (wide) {
            gle_warnif(SelectObject(dc, r->_text_font) == HGDI_ERROR);
            gle_warnif(!DrawTextW(dc, wide, -1, &line, DT_LEFT | DT_TOP));
            free(wide);
        }
    }
}

/* ------------------------------------------------------- Confirm availability */

/* The typed name is usable when it is not empty, and when a paired unit keeps
 * the media file's extension: the description file's name is derived from the
 * typed stem, so a different extension has no meaning there. */
static bool rename_name_ok(const RenameDialog* r, const char* typed)
{
    if (!typed || !typed[0]) return false;
    if (!r->_b) return true;
    return same_extension(path_basename(r->_a), typed);
}

static void rename_refresh_state(RenameDialog* r)
{
    char* typed = window_text_utf8(window_app(r->_owner), r->_field);
    bool ok = rename_name_ok(r, typed);
    free(typed);

    if (app_IsWindowEnabled(window_app(r->_owner), r->_confirm) != ok) {
        gle_warnif(!app_EnableWindow(window_app(r->_owner), r->_confirm, ok));
        gle_warnif(!app_InvalidateRect(window_app(r->_owner), r->_confirm, NULL, FALSE));
    }
}

bool rename_dialog_can_confirm(const RenameDialog* r)
{
    return r != NULL && app_IsWindowEnabled(window_app(r->_owner), r->_confirm) != FALSE;
}

/* ---------------------------------------------------------------- renaming */

/* `path` moved to `to`; false with the reason in util_last_error(). */
static bool rename_move_file(const char* from, const char* to)
{
    wchar_t* wfrom = wide_from_utf8(from);
    wchar_t* wto   = wide_from_utf8(to);
    bool ok = wfrom && wto && MoveFileW(wfrom, wto) != FALSE;
    free(wfrom);
    free(wto);

    if (!ok) {
        char* why = win_error_text(GetLastError());
        util_set_error("could not rename \"%s\" to \"%s\" (%s)",
                       path_basename(from), path_basename(to), why ? why : "unknown error");
        free(why);
    }
    return ok;
}

/* The two new paths of the unit: `typed` names the media file, the description
 * file takes the typed stem with its own extension. */
static bool rename_targets(const RenameDialog* r, const char* typed,
                           char** out_a, char** out_b)
{
    app_assert(r != NULL);
    app_assert(out_a != NULL);
    app_assert(out_b != NULL);

    char* dir = heap_parent_dir(r->_a);
    if (!dir) return false;

    *out_a = heap_join_path(dir, typed);
    *out_b = NULL;

    if (r->_b) {
        const char* dot = strrchr(typed, '.');
        size_t stem = dot ? (size_t)(dot - typed) : strlen(typed);
        const char* bext = strrchr(r->_b, '.');
        char* name = heap_format("%.*s%s", (int)stem, typed, bext ? bext : "");
        if (name) {
            *out_b = heap_join_path(dir, name);
            free(name);
        }
    }

    free(dir);
    return *out_a != NULL && (!r->_b || *out_b != NULL);
}

/* Move both files of the unit, rolling the first move back when the second one
 * fails. false with the reason in util_last_error(). */
static bool rename_files(const RenameDialog* r, const char* new_a, const char* new_b)
{
    bool a_moves = strcmp(new_a, r->_a) != 0;
    bool b_moves = r->_b && strcmp(new_b, r->_b) != 0;

    if (a_moves && !rename_move_file(r->_a, new_a)) return false;
    if (b_moves && !rename_move_file(r->_b, new_b)) {
        if (a_moves) {
            /* The pair is one unit: with the second move refused the first is
             * undone, so the unit is exactly what it was. */
            char* why = heap_strdup(util_last_error());
            if (!rename_move_file(new_a, r->_a))
                util_set_error("%s (undoing it failed: %s)",
                               why ? why : "unknown error", util_last_error());
            free(why);
        }
        return false;
    }
    return true;
}

/* The unit on screen renamed: the order entries and the pipeline follow the new
 * names. */
static void rename_show_unit(RenameDialog* r, const char* new_a, const char* new_b)
{
    ViewOrder* order = window_view_order(r->_owner);
    vo_rename(order, r->_a, new_a);
    if (r->_b) vo_rename(order, r->_b, new_b);

    Render* render = window_render(r->_owner);
    const char* item = split_item_path(render_split(render));
    const char* new_item = new_a;
    if (item && r->_b && strcmp(item, r->_b) == 0) new_item = new_b;

    render_show(render, new_item);
    ui_invalidate(render);
}

bool rename_dialog_confirm(RenameDialog* r)
{
    app_assert(r != NULL);

    char* typed = window_text_utf8(window_app(r->_owner), r->_field);
    if (!rename_name_ok(r, typed)) {
        error_set(&r->_error, "the name \"%s\" cannot be used: the description file keeps "
                              "its own extension", typed ? typed : "");
        free(typed);
        gle_warnif(!app_InvalidateRect(window_app(r->_owner), r->_hwnd, NULL, TRUE));
        return false;
    }

    char* new_a = NULL;
    char* new_b = NULL;
    if (!rename_targets(r, typed, &new_a, &new_b)) {
        free(typed);
        error_set(&r->_error, "%s", util_last_error());
        gle_warnif(!app_InvalidateRect(window_app(r->_owner), r->_hwnd, NULL, TRUE));
        return false;
    }
    free(typed);

    if (!rename_files(r, new_a, new_b)) {
        error_set(&r->_error, "%s", util_last_error());
        gle_warnif(!app_InvalidateRect(window_app(r->_owner), r->_hwnd, NULL, TRUE));
        free(new_a);
        free(new_b);
        return false;
    }

    rename_show_unit(r, new_a, new_b);
    rename_dialog_close(r);
    free(new_a);
    free(new_b);
    return true;
}

void rename_dialog_close(RenameDialog* r)
{
    if (r && app_IsWindow(window_app(r->_owner), r->_hwnd)) gle_warnif(!app_DestroyWindow(window_app(r->_owner), r->_hwnd));
}

/* --------------------------------------------------------------- message handling */

/* Enter confirms and Escape closes, whatever holds the keyboard focus. */
static LRESULT CALLBACK field_proc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp)
{
    RenameDialog* r = rename_object(app_GetParent(mainthread_try_getapp(), hwnd));
    if (r && msg == WM_KEYDOWN && (wp == VK_RETURN || wp == VK_ESCAPE)) {
        if (wp == VK_RETURN) rename_dialog_confirm(r);
        else                 rename_dialog_close(r);
        return 0;
    }
    return app_CallWindowProcW(mainthread_try_getapp(), r ? r->_field_proc : DefWindowProcW, hwnd, msg, wp, lp);
}

static LRESULT rename_command(RenameDialog* r, WPARAM wp)
{
    int id = LOWORD(wp);

    if (id == RENAME_ID_FIELD) {
        if (HIWORD(wp) == EN_CHANGE) rename_refresh_state(r);
        return 0;
    }
    if (id == RENAME_ID_CONFIRM) { rename_dialog_confirm(r); return 0; }
    if (id == RENAME_ID_CANCEL)  { rename_dialog_close(r);  return 0; }
    return 0;
}

/* The popup's object and controls: built once its window exists. NULL with the
 * reason in util_last_error(). */
static RenameDialog* rename_build(HWND hwnd, Window* owner)
{
    RenameDialog* r = (RenameDialog*)calloc(1, sizeof(RenameDialog));
    if (!r) { util_set_error("out of memory for the rename popup"); return NULL; }

    r->_hwnd  = hwnd;
    r->_owner = owner;
    gle_warnif(!app_SetWindowLongPtrW(window_app(owner), hwnd, GWLP_USERDATA, (LONG_PTR)r));

    MediaSplit* unit = render_split(window_render(owner));
    r->_a    = heap_strdup(split_side_a_path(unit));
    r->_b    = split_side_b_path(unit) ? heap_strdup(split_side_b_path(unit)) : NULL;
    if (!r->_a) {
        util_set_error("the popup has no media file to rename");
        rename_dialog_free(r);
        return NULL;
    }

    DWORD style = WS_CHILD | WS_TABSTOP | WS_VISIBLE | ES_AUTOHSCROLL;
    r->_field = app_CreateWindowExW(window_app(owner), 0, L"EDIT", L"", style, 0, 0, 1, 1,
                                hwnd, (HMENU)RENAME_ID_FIELD, NULL, r);
    r->_confirm = app_CreateWindowExW(window_app(owner), 0, L"BUTTON", L"Confirm",
                                  WS_CHILD | WS_TABSTOP | WS_VISIBLE | BS_OWNERDRAW,
                                  0, 0, 1, 1,
                                  hwnd, (HMENU)RENAME_ID_CONFIRM, NULL, r);
    r->_cancel = app_CreateWindowExW(window_app(owner), 0, L"BUTTON", L"Cancel",
                                 WS_CHILD | WS_TABSTOP | WS_VISIBLE | BS_OWNERDRAW,
                                 0, 0, 1, 1,
                                 hwnd, (HMENU)RENAME_ID_CANCEL, NULL, r);
    if (!r->_field || !r->_confirm || !r->_cancel) {
        util_set_error("could not create the rename popup's controls");
        rename_dialog_free(r);
        return NULL;
    }

    r->_field_proc = (WNDPROC)app_GetWindowLongPtrW(window_app(owner), r->_field, GWLP_WNDPROC);
    gle_warnif(!app_SetWindowLongPtrW(window_app(owner), r->_field, GWLP_WNDPROC, (LONG_PTR)field_proc));

    rename_make_fonts(r);
    rename_make_brushes(r);

    wchar_t* name = wide_of(path_basename(r->_a));
    int stem = 0;
    if (name) {
        gle_warnif(!app_SetWindowTextW(window_app(owner), r->_field, name));
        const wchar_t* dot = wcsrchr(name, L'.');
        stem = dot ? (int)(dot - name) : (int)wcslen(name);
        free(name);
    }

    rename_layout(r);

    app_SendMessageW(window_app(owner), r->_field, EM_SETSEL, 0, (LPARAM)stem);
    if (app_GetFocus(window_app(owner)) != r->_field) gle_warnif(!app_SetFocus(window_app(owner), r->_field));

    rename_refresh_state(r);
    return r;
}

static LRESULT CALLBACK rename_proc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp)
{
    RenameDialog* r = rename_object(hwnd);
    if (!r) return app_DefWindowProcW(mainthread_try_getapp(), hwnd, msg, wp, lp);

    switch (msg) {
        case WM_ACTIVATE:
            if (wp != WA_INACTIVE) gle_warnif(!app_SetFocus(window_app(r->_owner), r->_field));
            break;

        case WM_SIZE:
            rename_layout(r);
            return 0;

        case WM_DPICHANGED: {
            const RECT* suggested = (const RECT*)lp;
            rename_make_fonts(r);
            gle_warnif(!app_SetWindowPos(window_app(r->_owner), hwnd, NULL, suggested->left, suggested->top,
                                    suggested->right - suggested->left,
                                    suggested->bottom - suggested->top,
                                    SWP_NOZORDER | SWP_NOACTIVATE));
            rename_layout(r);
            return 0;
        }

        case WM_COMMAND:
            return rename_command(r, wp);

        case WM_KEYDOWN:
            if (wp == VK_RETURN) { rename_dialog_confirm(r); return 0; }
            if (wp == VK_ESCAPE) { rename_dialog_close(r);   return 0; }
            break;

        case WM_CTLCOLOREDIT:
            const Config* c = window_config(r->_owner);
            gle_warnif(SetTextColor((HDC)wp, RGB(color_bgr_getr(c->text_fg),
                                                 color_bgr_getg(c->text_fg),
                                                 color_bgr_getb(c->text_fg))) == CLR_INVALID);
            gle_warnif(SetBkColor((HDC)wp, RGB(color_bgr_getr(c->bar_bg),
                                               color_bgr_getg(c->bar_bg),
                                               color_bgr_getb(c->bar_bg))) == CLR_INVALID);
            return (LRESULT)r->_control_brush;

        case WM_DRAWITEM:
            rename_draw_item(r, (const DRAWITEMSTRUCT*)lp);
            return 0;

        case WM_PRINTCLIENT:
            rename_paint(r, (HDC)wp);
            return 0;

        case WM_ERASEBKGND:
            return 1;   /* WM_PAINT fills the client area itself */

        case WM_PAINT: {
            PAINTSTRUCT ps;
            HDC dc = app_BeginPaint(window_app(r->_owner), hwnd, &ps);
            gle_warnif(!dc);
            rename_paint(r, dc);
            app_EndPaint(window_app(r->_owner), hwnd, &ps);
            return 0;
        }

        case WM_CLOSE:
            gle_warnif(!app_DestroyWindow(window_app(r->_owner), hwnd));
            return 0;

        case WM_DESTROY:
            if (window_rename_popup(r->_owner) == hwnd) window_set_rename_popup(r->_owner, NULL);
            gle_warnif(!app_SetWindowLongPtrW(window_app(r->_owner), hwnd, GWLP_USERDATA, 0));
            rename_dialog_free(r);
            return 0;
    }
    return app_DefWindowProcW(window_app(r->_owner), hwnd, msg, wp, lp);
}

/* -------------------------------------------------------------- open/close */

static bool rename_register(void)
{
    WNDCLASSEXW wc;
    memset(&wc, 0, sizeof(wc));
    wc.cbSize        = sizeof(wc);
    wc.lpfnWndProc   = rename_proc;
    wc.hCursor       = LoadCursor(NULL, IDC_ARROW);
    gle_warnif(!wc.hCursor);
    wc.hIcon         = app_icon_handle(32);
    wc.lpszClassName = RENAME_CLASS;
    if (!RegisterClassExW(&wc) && GetLastError() != ERROR_CLASS_ALREADY_EXISTS) {
        util_set_error("could not register the rename popup class");
        return false;
    }
    return true;
}

RenameDialog* rename_dialog_of(Window* owner)
{
    app_assert(owner != NULL);
    return rename_object(window_rename_popup(owner));
}

RenameDialog* rename_dialog_open(Window* owner)
{
    app_assert(owner != NULL);

    RenameDialog* open = rename_dialog_of(owner);
    if (open) return open;

    MediaSplit* unit = render_split(window_render(owner));
    if (!split_item_path(unit) || !split_side_a_path(unit)) {
        util_set_error("there is no media to rename");
        return NULL;
    }

    if (!rename_register()) return NULL;

    UINT dpi = window_dpi(owner);
    HWND hwnd = app_CreateWindowExW(window_app(owner), 0, RENAME_CLASS, L"Rename",
                                WS_OVERLAPPEDWINDOW | WS_CLIPCHILDREN,
                                CW_USEDEFAULT, CW_USEDEFAULT,
                                dpi_scale(RENAME_CLIENT_W, dpi),
                                dpi_scale(RENAME_CLIENT_H, dpi),
                                window_handle(owner), NULL, NULL, NULL);
    if (!hwnd) {
        char* why = win_error_text(GetLastError());
        util_set_error("could not create the rename popup (%s)", why ? why : "unknown error");
        free(why);
        return NULL;
    }

    RenameDialog* r = rename_build(hwnd, owner);
    if (!r) {
        gle_warnif(!app_DestroyWindow(window_app(owner), hwnd));
        return NULL;
    }

    window_set_rename_popup(owner, hwnd);
    if (!stubs_active()) app_ShowWindow(window_app(owner), hwnd, SW_SHOW);
    return r;
}

bool rename_dialog_paired(const RenameDialog* r) { return r != NULL && r->_b != NULL; }

/* Everything the popup owns goes with its window. */
static void rename_dialog_free(RenameDialog* r)
{
    if (!r) return;

    free(r->_a);     r->_a     = NULL;
    free(r->_b);     r->_b     = NULL;
    free(r->_error); r->_error = NULL;

    if (r->_head_font)     gle_warnif(!DeleteObject(r->_head_font));
    if (r->_text_font)     gle_warnif(!DeleteObject(r->_text_font));
    if (r->_bg_brush)      gle_warnif(!DeleteObject(r->_bg_brush));
    if (r->_control_brush) gle_warnif(!DeleteObject(r->_control_brush));

    DBG_memset(r, sizeof(RenameDialog));
    free(r);
}

#ifndef WITHOUT_TESTS
HWND test_rename_field(const RenameDialog* r)      { return r ? r->_field  : NULL; }
HWND test_rename_button(const RenameDialog* r, const char* which)
{
    if (!r) return NULL;
    if (_stricmp(which, "confirm") == 0) return r->_confirm;
    if (_stricmp(which, "cancel")  == 0) return r->_cancel;
    return NULL;
}

char* test_rename_field_text(const RenameDialog* r) { return r ? window_text_utf8(window_app(r->_owner), r->_field) : NULL; }

void test_rename_selection(const RenameDialog* r, int* start, int* end)
{
    app_assert(r != NULL);
    app_assert(start != NULL);
    app_assert(end != NULL);

    DWORD a = 0, b = 0;
    app_SendMessageW(window_app(r->_owner), r->_field, EM_GETSEL, (WPARAM)&a, (LPARAM)&b);
    *start = (int)a;
    *end   = (int)b;
}

void test_rename_type(RenameDialog* r, const char* name)
{
    app_assert(r != NULL);
    rename_set_text(r, r->_field, name);
    rename_refresh_state(r);
}

bool test_rename_confirm_enabled(const RenameDialog* r)
{
    return r != NULL && app_IsWindowEnabled(window_app(r->_owner), r->_confirm) != FALSE;
}

char* test_rename_error_text(const RenameDialog* r)
{
    if (!r) return NULL;
    return heap_strdup(r->_error ? r->_error : "");
}

bool test_rename_rect(const RenameDialog* r, const char* which, int* x, int* y, int* w, int* h)
{
    app_assert(r != NULL);
    app_assert(x != NULL); app_assert(y != NULL); app_assert(w != NULL); app_assert(h != NULL);

    if (_stricmp(which, "heading") == 0) {
        *x = r->_pad; *y = r->_pad; *w = r->_head_w; *h = r->_head_h;
        return true;
    }
    if (_stricmp(which, "field") == 0) {
        *x = r->_pad; *y = r->_pad + r->_head_h + r->_gap;
        *w = r->_head_w; *h = r->_edit_h;
        return true;
    }
    if (_stricmp(which, "confirm") == 0) {
        *x = r->_pad; *y = r->_btn_y; *w = r->_btn_w; *h = r->_btn_h;
        return true;
    }
    if (_stricmp(which, "cancel") == 0) {
        *x = rename_smaller(r->_pad + r->_btn_w + r->_gap, r->_head_w + r->_pad - r->_btn_w);
        *y = r->_btn_y; *w = r->_btn_w; *h = r->_btn_h;
        return true;
    }
    if (_stricmp(which, "error") == 0) {
        if (!r->_error || !r->_error[0]) return false;
        *x = r->_pad; *y = r->_btn_y + r->_btn_h + r->_gap;
        *w = r->_head_w; *h = r->_err_h;
        return true;
    }
    return false;
}
#endif // !WITHOUT_TESTS
