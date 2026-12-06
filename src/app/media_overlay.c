#include "definc.h"
//

#include "media_overlay.h"

#include <string.h>

#include "window.h"
#include "render.h"
#include "config.h"
#include "util.h"
#include "ui_menu.h"

/* --------------------------------------------------------------------------
   What a media area shows when it has no pixels of its own: the "Loading..."
   overlay of a decode in flight, or the error text of a failed load with the
   "Open Externally" button next to it. Both are drawn into the composite
   buffer at the origin and size of the area they cover.
   -------------------------------------------------------------------------- */

void media_overlay_init(MediaOverlay* overlay)
{
    app_assert(overlay != NULL);
    memset(overlay, 0, sizeof(MediaOverlay));
}

void media_overlay_fini(MediaOverlay* overlay)
{
    app_assert(overlay != NULL);
    if (overlay->_open_externally_button && IsWindow(overlay->_open_externally_button))
        DestroyWindow(overlay->_open_externally_button);
    DBG_memset(overlay, sizeof(MediaOverlay));
}

void media_overlay_hide_open_button(MediaOverlay* overlay)
{
    app_assert(overlay != NULL);
    if (overlay->_open_externally_button && IsWindow(overlay->_open_externally_button))
        ShowWindow(overlay->_open_externally_button, SW_HIDE);
}

/* The button is a real window, so a handle is only usable while the window it
   belongs to still exists. */
static void ensure_open_button(MediaOverlay* overlay, Window* window)
{
    if (overlay->_open_externally_button) {
        if (IsWindow(overlay->_open_externally_button)) return;
        overlay->_open_externally_button = NULL;   /* the parent window is gone */
    }

    HWND parent = window_handle(window);
    if (!parent) return;

    /* The id is the command itself, tagged as a menu id: a click on this button
       dispatches CMD_OPEN_EXTERNALLY through the same path as a menu entry. */
    overlay->_open_externally_button = CreateWindowExW(0, L"BUTTON", L"Open Externally",
                                                       WS_CHILD | WS_VISIBLE | BS_PUSHBUTTON,
                                                       0, 0, 1, 1, parent,
                                                       (HMENU)(UINT_PTR)(MENU_COMMAND_BASE + CMD_OPEN_EXTERNALLY),
                                                       NULL, NULL);
    if (!overlay->_open_externally_button)
        util_set_error("could not create the open-externally control (error %lu)",
                       (unsigned long)GetLastError());
}

typedef struct TextLine { int start; int end; } TextLine;

/* Width of wide[from .. to-1] with the font currently selected in dc. */
static int text_width(HDC dc, const wchar_t* wide, int from, int to)
{
    SIZE ext;
    GetTextExtentPoint32W(dc, wide + from, to - from, &ext);
    return ext.cx;
}

/* Greedy word wrap: whole words stay on a line as long as they fit; a word
   wider than the area on its own is cut after the last character that still
   fits. Returns the number of lines. Each pass places at least one character,
   so both loops are bounded by `len`. */
static int wrap_lines(const wchar_t* wide, int len, HDC dc, int max_width, TextLine* lines)
{
    int n = 0;
    int i = 0;                     /* first character not yet placed on a line */

    while (i < len && n < len) {
        /* Separators before a new line: spaces inside it, newlines between
           lines. */
        while (i < len && (wide[i] == L' ' || wide[i] == L'\n')) ++i;
        if (i >= len) break;

        int line_start = i;
        int line_end   = i;        /* one past the last character of this line */

        while (i < len) {
            /* The spaces between the words of this line. */
            while (i < len && wide[i] == L' ') ++i;
            if (i >= len || wide[i] == L'\n') break;

            /* A word is never empty: the body runs before the separator test, so
               the first pass already leaves word_end past i, and each further
               pass advances it by one. At most len - i passes are possible. */
            int word_end = i;
            do {
                ++word_end;
            } while (word_end < len && wide[word_end] != L' ' && wide[word_end] != L'\n');

            if (text_width(dc, wide, line_start, word_end) <= max_width) {
                line_end = word_end;
                i = word_end;      /* at least one character consumed */
                continue;
            }

            if (line_end > line_start) break;   /* the word starts the next line */

            /* The line is empty and this word alone is too wide: keep the
               longest prefix that fits, at least one glyph. */
            int cut = line_start;
            while (cut < word_end && text_width(dc, wide, line_start, cut + 1) <= max_width)
                ++cut;
            line_end = cut > line_start ? cut : line_start + 1;
            break;
        }

        if (line_end <= line_start) line_end = line_start + 1;   /* never taken */

        lines[n].start = line_start;
        lines[n].end   = line_end;
        ++n;
        i = line_end;
    }

    return n;
}

void media_overlay_draw_error(MediaOverlay* overlay, Window* window, HDC dc,
                                  int area_w, int area_h, int ox, int oy,
                                  const char* error_text)
{
    app_assert(overlay != NULL);
    app_assert(error_text != NULL);

    const Config* c = config();
    int dpi  = (int)window_dpi(window);
    int pad  = dpi_scale(c->bar_pad, dpi);

    wchar_t* wide = wide_from_utf8(error_text);
    if (!wide) return;

    int len = (int)wcslen(wide);
    if (len <= 0) { free(wide); return; }

    /* The font is selected before anything is measured: the wrap, the line
       height and the drawn glyphs have to use the same font. */
    SelectObject(dc, render_text_font(window_render(window)));
    SetTextColor(dc, RGB(c->text_fg[0], c->text_fg[1], c->text_fg[2]));
    SetBkMode(dc, TRANSPARENT);

    int max_line = area_w - 2 * pad;
    if (max_line < 8) max_line = 8;

    TextLine* lines = (TextLine*)heap_alloc((size_t)(len + 1) * sizeof(TextLine));
    if (!lines) { free(wide); return; }

    int line_count = wrap_lines(wide, len, dc, max_line, lines);
    if (line_count <= 0) {
        free(lines);
        free(wide);
        return;
    }

    SIZE measure;
    GetTextExtentPoint32W(dc, L"W", 1, &measure);
    int line_h  = measure.cy;
    int gap     = line_h / 2;
    int block_h = line_count * line_h + (line_count - 1) * gap;

    int bw = dpi_scale(c->button_w, dpi);
    int bh = dpi_scale(c->button_h, dpi);
    if (bw > area_w) bw = area_w;
    if (bh > area_h) bh = area_h;
    if (bw < 1) bw = 1;
    if (bh < 1) bh = 1;

    int block_top = (area_h - block_h - gap - bh) / 2;
    if (block_top < 0) block_top = 0;

    /* Text and the button never leave the media area. */
    SelectClipRgn(dc, NULL);
    IntersectClipRect(dc, ox, oy, ox + area_w, oy + area_h);

    for (int i = 0; i < line_count; ++i) {
        int ext = text_width(dc, wide, lines[i].start, lines[i].end);
        int x = (area_w - ext) / 2;
        if (x < 0) x = 0;
        TextOutW(dc, ox + x, oy + block_top + i * (line_h + gap), wide + lines[i].start,
                 lines[i].end - lines[i].start);
    }

    int button_top = block_top + block_h + gap;
    if (button_top + bh > area_h) button_top = area_h - bh;
    if (button_top < 0) button_top = 0;

    ensure_open_button(overlay, window);
    if (overlay->_open_externally_button && IsWindow(overlay->_open_externally_button)) {
        HWND btn = overlay->_open_externally_button;
        SendMessageW(btn, WM_SETFONT, (WPARAM)render_text_font(window_render(window)), TRUE);
        ShowWindow(btn, SW_SHOW);
        SetWindowPos(btn, NULL, (area_w - bw) / 2, button_top, bw, bh, SWP_NOZORDER);
    }

    SelectClipRgn(dc, NULL);

    free(lines);
    free(wide);
}

/* The ink of the overlay's shadow: the extreme that stands farthest from the
   configured text colour, so the glyphs stay readable on a background that
   matches that colour (a previous media whose pixels are the text colour). */
void media_overlay_shadow_rgb(int* r, int* g, int* b)
{
    const Config* c = config();
    int lum = (c->text_fg[0] * 299 + c->text_fg[1] * 587 + c->text_fg[2] * 114) / 1000;
    *r = lum >= 128 ? 0 : 255;
    *g = lum >= 128 ? 0 : 255;
    *b = lum >= 128 ? 0 : 255;
}

/* The shadow sits one device pixel down and to the right of the glyphs. */
void media_overlay_draw_loading(Window* window, HDC dc, int area_w, int area_h,
                                  int ox, int oy)
{
    const Config* c = config();
    static const wchar_t text[] = L"Loading...";
    int len = (int)wcslen(text);

    SelectObject(dc, render_text_font(window_render(window)));
    SetBkMode(dc, TRANSPARENT);

    SIZE ext;
    GetTextExtentPoint32W(dc, text, len, &ext);

    int x = ox + (area_w - ext.cx) / 2;
    int y = oy + (area_h - ext.cy) / 2;

    SelectClipRgn(dc, NULL);
    IntersectClipRect(dc, ox, oy, ox + area_w, oy + area_h);

    int sr, sg, sb;
    media_overlay_shadow_rgb(&sr, &sg, &sb);
    SetTextColor(dc, RGB(sr, sg, sb));
    TextOutW(dc, x + 1, y + 1, text, len);

    SetTextColor(dc, RGB(c->text_fg[0], c->text_fg[1], c->text_fg[2]));
    TextOutW(dc, x, y, text, len);
    SelectClipRgn(dc, NULL);
}

#ifndef WITHOUT_TESTS
HWND test_media_open_button(const MediaOverlay* overlay)
{
    app_assert(overlay != NULL);
    return overlay->_open_externally_button;
}
#endif // !WITHOUT_TESTS
