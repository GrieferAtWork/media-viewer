#include "ui_settings_priv.h"

#include "config.h"
#include "render.h"
#include "util.h"

/* --------------------------------------------------------------------------
   ui_settings_paint.c - the panel background, the warning band, the status
   line, the row labels, the colour swatches, and the faces of the owner-drawn
   footer buttons, revert/reset icons and trigger chips.
   -------------------------------------------------------------------------- */

static void draw_text(HDC dc, const char* utf8, RECT r, HFONT font, COLORREF color)
{
    wchar_t* wide = wide_from_utf8(utf8 ? utf8 : "");
    if (!wide) return;
    SelectObject(dc, font);
    SetTextColor(dc, color);
    SetBkMode(dc, TRANSPARENT);
    DrawTextW(dc, wide, -1, &r, DT_LEFT | DT_TOP | DT_SINGLELINE);
    free(wide);
}

/* #rrggbb and the #rgb shorthand; anything else is not a colour. */
bool settings_hex_to_rgb(const char* hex, int* r, int* g, int* b)
{
    if (!hex) return false;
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
    *r = v[0]; *g = v[1]; *b = v[2];
    return true;
}

void settings_paint(SettingsWindow* s, HDC dc)
{
    RECT client;
    if (!GetClientRect(s->_hwnd, &client)) return;
    int w = client.right - client.left;
    int h = client.bottom - client.top;

    const Config* c = config();
    COLORREF ink  = RGB(c->text_fg[0], c->text_fg[1], c->text_fg[2]);
    UINT dpi = GetDpiForWindow(s->_hwnd);

    FillRect(dc, &client, s->_bg_brush);
    SetBkMode(dc, TRANSPARENT);

    RECT band = { 0, 0, w, s->_tab_h };
    FillRect(dc, &band, s->_band_brush);
    RECT foot = { 0, h - s->_foot_h, w, h };
    FillRect(dc, &foot, s->_band_brush);

    int foot_base = dpi_scale(SET_FOOT_H, dpi);
    int foot_top  = h - s->_foot_h;

    char status[64];
    if (s->_pending == 0) strcpy(status, "no changes");
    else sprintf(status, "%d pending change%s", s->_pending, s->_pending == 1 ? "" : "s");
    draw_text(dc, status,
              (RECT){ s->_pad, h - foot_base + dpi_scale(6, dpi),
                      w - 4 * dpi_scale(SET_BTN_W, dpi), h - dpi_scale(6, dpi) },
              s->_small_font, ink);

    int lines = config_warnings_count(&s->_warnings);
    if (lines > SET_MAX_WARN) lines = SET_MAX_WARN;
    for (int i = 0; i < lines; ++i) {
        int wy = foot_top + i * dpi_scale(SET_WARN_H, dpi);
        draw_text(dc, config_warnings_at(&s->_warnings, i),
                  (RECT){ s->_pad, wy, w - s->_pad, wy + dpi_scale(SET_WARN_H, dpi) },
                  s->_mono_font, ink);
    }

    RECT panel = { 0, s->_panel_top, w, h - s->_foot_h };
    IntersectClipRect(dc, panel.left, panel.top, panel.right, panel.bottom);

    for (int r = 0; r < s->_row_count; ++r) {
        const SettingsRow* row = &s->_rows[r];
        int ty = row->cy;
        if (ty >= panel.bottom || ty + row->h <= panel.top) continue;

        if (row->type == ROW_FILTER) {
            draw_text(dc, "Filter", (RECT){ s->_pad, ty, row->cx, ty + row->h }, s->_label_font, ink);
            continue;
        }
        if (row->type == ROW_SECTION) {
            draw_text(dc, row->head, (RECT){ s->_pad, ty, w, ty + row->h }, s->_head_font, ink);
            continue;
        }
        if (row->type != ROW_CONTROL) continue;

        const ConfigKey* key = &config_key_table(NULL)[row->key];
        draw_text(dc, row->head, (RECT){ s->_pad + s->_indent, ty, row->cx, ty + row->h },
                  (s->_tab == ALL_TAB && s->_changed[row->key]) ? s->_italic_font : s->_label_font, ink);

        if (key->kind == CFG_COLOUR) {
            char* text = config_value_text(&s->_stage, key);
            int cr, cg, cb;
            if (settings_hex_to_rgb(text, &cr, &cg, &cb)) {
                HBRUSH br = CreateSolidBrush(RGB(cr, cg, cb));
                RECT sw = { row->sx, row->sy, row->sx + row->sw, row->sy + row->sh };
                FillRect(dc, &sw, br);
                DeleteObject(br);
                FrameRect(dc, &sw, s->_band_brush);   /* dark swatches on a dark panel */
            }
            free(text);
        }
    }
}

static void draw_face(HDC dc, const RECT* face, const Config* c, const char* text, bool disabled)
{
    COLORREF fill = disabled ? RGB(c->bar_bg[0], c->bar_bg[1], c->bar_bg[2])
                             : RGB(settings_larger(0, settings_smaller(255, c->bar_bg[0] + 40)),
                                 settings_larger(0, settings_smaller(255, c->bar_bg[1] + 40)),
                                 settings_larger(0, settings_smaller(255, c->bar_bg[2] + 40)));
    HBRUSH br = CreateSolidBrush(fill);
    FillRect(dc, face, br);
    DeleteObject(br);

    wchar_t* wide = wide_from_utf8(text ? text : "");
    if (!wide) return;
    SetTextColor(dc, disabled ? RGB(c->text_fg[0] / 2, c->text_fg[1] / 2, c->text_fg[2] / 2)
                              : RGB(c->text_fg[0], c->text_fg[1], c->text_fg[2]));
    RECT r = *face;
    DrawTextW(dc, wide, -1, &r, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
    free(wide);
}

static void draw_glyph(HDC dc, const RECT* face, SettingsWindow* s,
                       const Config* c, const wchar_t* text, bool disabled)
{
    if (disabled) {
        FillRect(dc, face, s->_band_brush);
        SetTextColor(dc, RGB(c->text_fg[0] / 2, c->text_fg[1] / 2, c->text_fg[2] / 2));
    } else {
        HBRUSH br = CreateSolidBrush(RGB(settings_larger(0, settings_smaller(255, c->bar_bg[0] + 40)),
                                         settings_larger(0, settings_smaller(255, c->bar_bg[1] + 40)),
                                         settings_larger(0, settings_smaller(255, c->bar_bg[2] + 40))));
        FillRect(dc, face, br);
        DeleteObject(br);
        SetTextColor(dc, RGB(c->text_fg[0], c->text_fg[1], c->text_fg[2]));
    }
    SelectObject(dc, s->_label_font);
    RECT r = *face;
    DrawTextW(dc, text, -1, &r, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
}

void settings_draw_item(SettingsWindow* s, const DRAWITEMSTRUCT* dis)
{
    const Config* c = config();

    /* The owner's paint DC is clipped by WS_CLIPCHILDREN, so the face is drawn
       into the control's own window DC. */
    HDC dc = GetDC(dis->hwndItem);
    if (!dc) return;
    SetBkMode(dc, TRANSPARENT);
    SelectObject(dc, s->_label_font);

    RECT face = { 0, 0,
                  (int)(dis->rcItem.right - dis->rcItem.left),
                  (int)(dis->rcItem.bottom - dis->rcItem.top) };
    int id = (int)dis->CtlID;

    if (id == SET_ID_APPLY)  { draw_face(dc, &face, c, "Apply",  (dis->itemState & ODS_DISABLED) != 0); ReleaseDC(dis->hwndItem, dc); return; }
    if (id == SET_ID_SAVE)   { draw_face(dc, &face, c, "Save",   (dis->itemState & ODS_DISABLED) != 0); ReleaseDC(dis->hwndItem, dc); return; }
    if (id == SET_ID_CANCEL) { draw_face(dc, &face, c, "Cancel", (dis->itemState & ODS_DISABLED) != 0); ReleaseDC(dis->hwndItem, dc); return; }

    if (id >= SET_ID_REVERT && id < SET_ID_REVERT + config_key_count()) {
        const wchar_t revert[2] = { L'\u21ba', 0 };
        draw_glyph(dc, &face, s, c, revert, (dis->itemState & ODS_DISABLED) != 0);
        ReleaseDC(dis->hwndItem, dc);
        return;
    }

    if (id >= SET_ID_RESET && id < SET_ID_RESET + config_key_count()) {
        const wchar_t reset[2] = { L'\u2299', 0 };
        draw_glyph(dc, &face, s, c, reset, (dis->itemState & ODS_DISABLED) != 0);
        ReleaseDC(dis->hwndItem, dc);
        return;
    }

    if (id >= SET_ID_CHIP) {
        wchar_t text[256];
        GetWindowTextW(dis->hwndItem, text, (int)(sizeof(text) / sizeof(text[0])));
        draw_glyph(dc, &face, s, c, text, false);
        ReleaseDC(dis->hwndItem, dc);
    }
}
