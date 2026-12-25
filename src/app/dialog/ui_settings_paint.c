#include "../application_windows.h"
#include "ui_settings_priv.h"

#include "../config.h"
#include "../render.h"
#include "../util.h"
#include "../application.h"   /* app_config */

/* --------------------------------------------------------------------------
   ui_settings_paint.c - the status band: its window class, its painting and the
   status text and warning lines it carries, plus the owner-drawn faces of the
   footer buttons, revert/reset icons, trigger chips and colour swatches. The
   page itself is painted by ui_settings_panel.c.
   -------------------------------------------------------------------------- */

void settings_draw_text(HDC dc, const char* utf8, RECT r, HFONT font, COLORREF color)
{
    wchar_t* wide = wide_from_utf8(utf8 ? utf8 : "");
    if (!wide) return;
    gle_warnif(SelectObject(dc, font) == HGDI_ERROR);
    gle_warnif(SetTextColor(dc, color) == CLR_INVALID);
    gle_warnif(!SetBkMode(dc, TRANSPARENT));
    gle_warnif(!DrawTextW(dc, wide, -1, &r, DT_LEFT | DT_TOP | DT_SINGLELINE));
    free(wide);
}

/* #rrggbb and the #rgb shorthand; anything else is not a colour. */
bool settings_hex_to_rgb(const char* hex, color_bgr* out)
{
    if (!hex || !out) return false;
    const char* p = (hex[0] == '#') ? hex + 1 : hex;
    size_t n = strlen(p);
    if (n != 6 && n != 3) return false;

    int v[3] = { 0, 0, 0 };
    for (size_t i = 0; i < n; ++i) {
        char ch = p[i];
        int d;
        if (ch >= '0' && ch <= '9')      d = ch - '0';
        else if (ch >= 'a' && ch <= 'f') d = ch - 'a' + 10;
        else if (ch >= 'A' && ch <= 'F') d = ch - 'A' + 10;
        else return false;
        if (n == 6) v[i / 2] = v[i / 2] * 16 + d;
        else        v[i]     = d * 17;
    }
    *out = color_bgr_of(v[2], v[1], v[0]);
    return true;
}

/* The status band is a child window of its own: it paints the band face, the
   status line and the warning lines, and owns the footer buttons. */
bool settings_foot_register(void)
{
    WNDCLASSEXW wc;
    memset(&wc, 0, sizeof(wc));
    wc.cbSize        = sizeof(wc);
    wc.lpfnWndProc   = settings_foot_proc;
    wc.hCursor       = LoadCursor(NULL, IDC_ARROW);
    gle_warnif(!wc.hCursor);
    wc.lpszClassName = SETTINGS_FOOT_CLASS;

    if (!RegisterClassExW(&wc) && GetLastError() != ERROR_CLASS_ALREADY_EXISTS) {
        util_set_error("could not register the status band class");
        return false;
    }
    return true;
}

void settings_foot_paint(SettingsWindow* s, HDC dc)
{
    app_assert(s != NULL);
    app_assert(dc != NULL);

    RECT band;
    if (!app_GetClientRect(s->_app, s->_foot, &band)) return;

    const Config* c = app_config(s->_app);
    COLORREF ink = RGB(color_bgr_getr(c->text_fg),
                       color_bgr_getg(c->text_fg),
                       color_bgr_getb(c->text_fg));
    UINT dpi = app_GetDpiForWindow(s->_app, s->_hwnd);

    gle_warnif(!FillRect(dc, &band, s->_band_brush));
    gle_warnif(!SetBkMode(dc, TRANSPARENT));

    int lines = config_warnings_count(&s->_warnings);
    if (lines > SET_MAX_WARN) lines = SET_MAX_WARN;
    for (int i = 0; i < lines; ++i) {
        int wy = i * dpi_scale(SET_WARN_H, dpi);
        settings_draw_text(dc, config_warnings_at(&s->_warnings, i),
                           (RECT){ s->_pad, wy, band.right - s->_pad,
                                   wy + dpi_scale(SET_WARN_H, dpi) },
                           s->_mono_font, ink);
    }

    char status[64];
    if (s->_pending == 0) strcpy(status, "no changes");
    else sprintf(status, "%d pending change%s", s->_pending, s->_pending == 1 ? "" : "s");

    int text_top = band.bottom - dpi_scale(SET_FOOT_H, dpi) + dpi_scale(6, dpi);
    settings_draw_text(dc, status,
                       (RECT){ s->_pad, text_top,
                               band.right - 4 * dpi_scale(SET_BTN_W, dpi),
                               band.bottom },
                       s->_small_font, ink);
}

LRESULT CALLBACK settings_foot_proc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp)
{
    Application* app = mainthread_try_getapp();
    SettingsWindow* s = (SettingsWindow*)app_GetWindowLongPtrW(app, hwnd, GWLP_USERDATA);
    if (!s) return app_DefWindowProcW(app, hwnd, msg, wp, lp);

    switch (msg) {
        case WM_PAINT: {
            PAINTSTRUCT ps;
            gle_warnif(!app_BeginPaint(s->_app, hwnd, &ps));
            settings_foot_paint(s, ps.hdc);
            app_EndPaint(s->_app, hwnd, &ps);
            return 0;
        }

        case WM_PRINTCLIENT:
            settings_foot_paint(s, (HDC)wp);
            return 0;

        case WM_DRAWITEM:
            settings_draw_item(s, (const DRAWITEMSTRUCT*)lp);
            return 0;

        case WM_COMMAND:
            return settings_command(s, wp, lp);
    }
    return app_DefWindowProcW(s->_app, hwnd, msg, wp, lp);
}

static void draw_face(HDC dc, const RECT* face, const Config* c, const char* text, bool disabled)
{
    COLORREF fill = disabled ? RGB(color_bgr_getr(c->bar_bg), color_bgr_getg(c->bar_bg), color_bgr_getb(c->bar_bg))
                             : RGB(settings_larger(0, settings_smaller(255, color_bgr_getr(c->bar_bg) + 40)),
                                   settings_larger(0, settings_smaller(255, color_bgr_getg(c->bar_bg) + 40)),
                                   settings_larger(0, settings_smaller(255, color_bgr_getb(c->bar_bg) + 40)));
    HBRUSH br = CreateSolidBrush(fill);
    gle_warnif(!br);
    gle_warnif(!FillRect(dc, face, br));
    gle_warnif(!DeleteObject(br));

    wchar_t* wide = wide_from_utf8(text ? text : "");
    if (!wide) return;
    gle_warnif(SetTextColor(dc, disabled ? RGB(color_bgr_getr(c->text_fg) / 2, color_bgr_getg(c->text_fg) / 2, color_bgr_getb(c->text_fg) / 2)
                                         : RGB(color_bgr_getr(c->text_fg), color_bgr_getg(c->text_fg), color_bgr_getb(c->text_fg))) == CLR_INVALID);
    RECT r = *face;
    gle_warnif(!DrawTextW(dc, wide, -1, &r, DT_CENTER | DT_VCENTER | DT_SINGLELINE));
    free(wide);
}

static void draw_glyph(HDC dc, const RECT* face, SettingsWindow* s,
                       const Config* c, const wchar_t* text, bool disabled)
{
    if (disabled) {
        gle_warnif(!FillRect(dc, face, s->_band_brush));
        gle_warnif(SetTextColor(dc, RGB(color_bgr_getr(c->text_fg) / 2, color_bgr_getg(c->text_fg) / 2, color_bgr_getb(c->text_fg) / 2)) == CLR_INVALID);
    } else {
        HBRUSH br = CreateSolidBrush(RGB(settings_larger(0, settings_smaller(255, color_bgr_getr(c->bar_bg) + 40)),
                                         settings_larger(0, settings_smaller(255, color_bgr_getg(c->bar_bg) + 40)),
                                         settings_larger(0, settings_smaller(255, color_bgr_getb(c->bar_bg) + 40))));
        gle_warnif(!br);
        gle_warnif(!FillRect(dc, face, br));
        gle_warnif(!DeleteObject(br));
        gle_warnif(SetTextColor(dc, RGB(color_bgr_getr(c->text_fg), color_bgr_getg(c->text_fg), color_bgr_getb(c->text_fg))) == CLR_INVALID);
    }
    gle_warnif(SelectObject(dc, s->_label_font) == HGDI_ERROR);
    RECT r = *face;
    gle_warnif(!DrawTextW(dc, text, -1, &r, DT_CENTER | DT_VCENTER | DT_SINGLELINE));
}

void settings_draw_item(SettingsWindow* s, const DRAWITEMSTRUCT* dis)
{
    app_assert(s != NULL);
    app_assert(dis != NULL);

    const Config* c = app_config(s->_app);
    HDC dc = dis->hDC;
    if (!dc) return;

    gle_warnif(!SetBkMode(dc, TRANSPARENT));
    gle_warnif(SelectObject(dc, s->_label_font) == HGDI_ERROR);

    RECT face = { 0, 0,
                  (int)(dis->rcItem.right - dis->rcItem.left),
                  (int)(dis->rcItem.bottom - dis->rcItem.top) };
    int id = (int)dis->CtlID;
    const wchar_t revert[2] = { L'\u21ba', 0 };
    const wchar_t reset[2]  = { L'\u2299', 0 };

    if (id == SET_ID_APPLY)       draw_face(dc, &face, c, "Apply",  (dis->itemState & ODS_DISABLED) != 0);
    else if (id == SET_ID_SAVE)   draw_face(dc, &face, c, "Save",   (dis->itemState & ODS_DISABLED) != 0);
    else if (id == SET_ID_CANCEL) draw_face(dc, &face, c, "Cancel", (dis->itemState & ODS_DISABLED) != 0);
    else if (id >= SET_ID_REVERT && id < SET_ID_REVERT + config_key_count())
        draw_glyph(dc, &face, s, c, revert, (dis->itemState & ODS_DISABLED) != 0);
    else if (id >= SET_ID_RESET && id < SET_ID_RESET + config_key_count())
        draw_glyph(dc, &face, s, c, reset, (dis->itemState & ODS_DISABLED) != 0);
    else if (id >= SET_ID_CONTROL && id < SET_ID_REVERT &&
             config_key_table()[id - SET_ID_CONTROL].kind == CFG_FONT) {
        /* A font key's control is a button carrying the face name it uses. */
        wchar_t text[256];
        gle_warnif(!app_GetWindowTextW(s->_app, dis->hwndItem, text, (int)(sizeof(text) / sizeof(text[0]))));
        draw_glyph(dc, &face, s, c, text, (dis->itemState & ODS_DISABLED) != 0);
    }
    else if (id >= SET_ID_SWATCH && id < SET_ID_SWATCH + config_key_count()) {
        /* The colour preview: the staged colour, framed so a swatch the same
           colour as the page is still a swatch. */
        const ConfigKey* key = &config_key_table()[id - SET_ID_SWATCH];
        char* text = config_value_text(&s->_stage, key);
        color_bgr staged = color_bgr_of(0, 0, 0);
        if (settings_hex_to_rgb(text, &staged)) {
            HBRUSH br = CreateSolidBrush(RGB(color_bgr_getr(staged),
                                             color_bgr_getg(staged),
                                             color_bgr_getb(staged)));
            gle_warnif(!br);
            gle_warnif(!FillRect(dc, &face, br));
            gle_warnif(!DeleteObject(br));
        }
        free(text);
        FrameRect(dc, &face, s->_band_brush);
    }
    else if (id >= SET_ID_CHIP) {
        wchar_t text[256];
        gle_warnif(!app_GetWindowTextW(s->_app, dis->hwndItem, text, (int)(sizeof(text) / sizeof(text[0]))));
        draw_glyph(dc, &face, s, c, text, false);
    }
}
