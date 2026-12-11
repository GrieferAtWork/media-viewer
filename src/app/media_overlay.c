#include "definc.h"

#include "media_overlay.h"

#include <string.h>

#include "window.h"
#include "render.h"
#include "config.h"
#include "util.h"
#include "ui_menu.h"
#include "input.h"

/* --------------------------------------------------------------------------
   What a media area shows while its media is not on screen: the "Loading..."
   overlay of a decode in flight - drawn over a preview standing in for that
   media, or over an area with no pixels at all - or the error text of a failed
   load with the "Open Externally" and "Retry" buttons next to each other. Both
   are drawn into the composite buffer at the origin and size of the area they
   cover.
   -------------------------------------------------------------------------- */

/* Logical pixels between the two controls of the error view. */
#define ERROR_BUTTON_GAP_LOGICAL 8

void media_overlay_init(MediaOverlay* overlay)
{
    app_assert(overlay != NULL);
    memset(overlay, 0, sizeof(MediaOverlay));
}

void media_overlay_fini(MediaOverlay* overlay)
{
    app_assert(overlay != NULL);
    if (overlay->_open_externally_button && IsWindow(overlay->_open_externally_button))
        gle_warnif(!DestroyWindow(overlay->_open_externally_button));
    if (overlay->_retry_button && IsWindow(overlay->_retry_button))
        gle_warnif(!DestroyWindow(overlay->_retry_button));
    DBG_memset(overlay, sizeof(MediaOverlay));
}

void media_overlay_hide_error_buttons(MediaOverlay* overlay)
{
    app_assert(overlay != NULL);
    if (overlay->_open_externally_button && IsWindow(overlay->_open_externally_button))
        ShowWindow(overlay->_open_externally_button, SW_HIDE);
    if (overlay->_retry_button && IsWindow(overlay->_retry_button))
        ShowWindow(overlay->_retry_button, SW_HIDE);
}

/* The controls are real windows, so a handle is only usable while the window it
   belongs to still exists. */
static HWND ensure_button(MediaOverlay* overlay, HWND* slot, Window* window,
                          const wchar_t* text, Command cmd, const char* what)
{
    if (*slot && IsWindow(*slot)) return *slot;
    *slot = NULL;   /* the parent window is gone */

    HWND parent = window_handle(window);
    if (!parent) return NULL;

    /* The id is the command itself, tagged as a menu id: a click on this button
       dispatches that command through the same path as a menu entry. */
    *slot = CreateWindowExW(0, L"BUTTON", text,
                            WS_CHILD | WS_VISIBLE | BS_PUSHBUTTON,
                            0, 0, 1, 1, parent,
                            (HMENU)(UINT_PTR)(MENU_COMMAND_BASE + cmd),
                            NULL, NULL);
    if (!*slot) {
        char* why = win_error_text(GetLastError());
        util_set_error("could not create the %s control (error %s)", what, why);
        free(why);
    }
    return *slot;
}

typedef struct TextLine { int start; int end; } TextLine;

/* Width of wide[from .. to-1] with the font currently selected in dc. */
static int text_width(HDC dc, const wchar_t* wide, int from, int to)
{
    SIZE ext;
    gle_warnif(!GetTextExtentPoint32W(dc, wide + from, to - from, &ext));
    return ext.cx;
}

/* Greedy word wrap: whole words stay on a line as long as they fit; a word
   wider than the area on its own is cut after the last character that still
   fits. Returns the number of lines. Each pass places at least one character,
   so both loops are bounded by `len`. */
static int wrap_lines(const Config* cfg, const wchar_t* wide, int len, HDC dc,
                        int max_width, TextLine* lines)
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

    const Config* c = window_config(window);
    int dpi  = (int)window_dpi(window);
    int pad  = dpi_scale(c->bar_pad, dpi);

    wchar_t* wide = wide_from_utf8(error_text);
    if (!wide) return;

    int len = (int)wcslen(wide);
    if (len <= 0) { free(wide); return; }

    /* The font is selected before anything is measured: the wrap, the line
       height and the drawn glyphs have to use the same font. */
    gle_warnif(SelectObject(dc, render_text_font(window_render(window))) == HGDI_ERROR);
    gle_warnif(SetTextColor(dc, RGB(c->text_fg[0], c->text_fg[1], c->text_fg[2])) == CLR_INVALID);
    gle_warnif(!SetBkMode(dc, TRANSPARENT));

    int max_line = area_w - 2 * pad;
    if (max_line < 8) max_line = 8;

    TextLine* lines = (TextLine*)heap_alloc((size_t)(len + 1) * sizeof(TextLine));
    if (!lines) { free(wide); return; }

    int line_count = wrap_lines(c, wide, len, dc, max_line, lines);
    if (line_count <= 0) {
        free(lines);
        free(wide);
        return;
    }

    SIZE measure;
    gle_warnif(!GetTextExtentPoint32W(dc, L"W", 1, &measure));
    int line_h  = measure.cy;
    int gap     = line_h / 2;
    int block_h = line_count * line_h + (line_count - 1) * gap;

    int bw = dpi_scale(c->button_w, dpi);
    int bh = dpi_scale(c->button_h, dpi);
    int bgap = dpi_scale(ERROR_BUTTON_GAP_LOGICAL, dpi);
    if (2 * bw + bgap > area_w) bw = (area_w - bgap) / 2;
    if (bw > area_w) bw = area_w;
    if (bh > area_h) bh = area_h;
    if (bw < 1) bw = 1;
    if (bh < 1) bh = 1;

    int block_top = (area_h - block_h - gap - bh) / 2;
    if (block_top < 0) block_top = 0;

    /* Text and the buttons never leave the media area. */
    gle_warnif(!SelectClipRgn(dc, NULL));
    gle_warnif(!IntersectClipRect(dc, ox, oy, ox + area_w, oy + area_h));

    for (int i = 0; i < line_count; ++i) {
        int ext = text_width(dc, wide, lines[i].start, lines[i].end);
        int x = (area_w - ext) / 2;
        if (x < 0) x = 0;
        gle_warnif(!TextOutW(dc, ox + x, oy + block_top + i * (line_h + gap), wide + lines[i].start,
                            lines[i].end - lines[i].start));
    }

    int button_top = block_top + block_h + gap;
    if (button_top + bh > area_h) button_top = area_h - bh;
    if (button_top < 0) button_top = 0;

    /* The pair is centred as a whole: "Open Externally" then "Retry". */
    int row_left = (area_w - (2 * bw + bgap)) / 2;
    if (row_left < 0) row_left = 0;

    HFONT font = render_text_font(window_render(window));

    HWND open = ensure_button(overlay, &overlay->_open_externally_button, window,
                              L"Open Externally", CMD_OPEN_EXTERNALLY, "open-externally");
    HWND retry = ensure_button(overlay, &overlay->_retry_button, window,
                               L"Retry", CMD_RELOAD, "retry");

    if (open && IsWindow(open)) {
        SendMessageW(open, WM_SETFONT, (WPARAM)font, TRUE);
        ShowWindow(open, SW_SHOW);
        gle_warnif(!SetWindowPos(open, NULL, row_left, button_top, bw, bh, SWP_NOZORDER));
    }
    if (retry && IsWindow(retry)) {
        SendMessageW(retry, WM_SETFONT, (WPARAM)font, TRUE);
        ShowWindow(retry, SW_SHOW);
        gle_warnif(!SetWindowPos(retry, NULL, row_left + bw + bgap, button_top, bw, bh, SWP_NOZORDER));
    }

    gle_warnif(!SelectClipRgn(dc, NULL));

    free(lines);
    free(wide);
}

/* The ink of the overlay's shadow: the extreme that stands farthest from the
   configured text colour, so the glyphs stay readable on a background that
   matches that colour (a previous media whose pixels are the text colour). */
void media_overlay_shadow_rgb(const Config* cfg, int* r, int* g, int* b)
{
    int lum = (cfg->text_fg[0] * 299 + cfg->text_fg[1] * 587 + cfg->text_fg[2] * 114) / 1000;
    *r = lum >= 128 ? 0 : 255;
    *g = lum >= 128 ? 0 : 255;
    *b = lum >= 128 ? 0 : 255;
}

/* The shadow sits one device pixel down and to the right of the glyphs. */
void media_overlay_draw_loading(Window* window, HDC dc, int area_w, int area_h,
                                  int ox, int oy)
{
    const Config* c = window_config(window);
    static const wchar_t text[] = L"Loading...";
    int len = (int)wcslen(text);

    gle_warnif(SelectObject(dc, render_text_font(window_render(window))) == HGDI_ERROR);
    gle_warnif(!SetBkMode(dc, TRANSPARENT));

    SIZE ext;
    gle_warnif(!GetTextExtentPoint32W(dc, text, len, &ext));

    int x = ox + (area_w - ext.cx) / 2;
    int y = oy + (area_h - ext.cy) / 2;

    gle_warnif(!SelectClipRgn(dc, NULL));
    gle_warnif(!IntersectClipRect(dc, ox, oy, ox + area_w, oy + area_h));

    int sr, sg, sb;
    media_overlay_shadow_rgb(c, &sr, &sg, &sb);
    gle_warnif(SetTextColor(dc, RGB(sr, sg, sb)) == CLR_INVALID);
    gle_warnif(!TextOutW(dc, x + 1, y + 1, text, len));

    gle_warnif(SetTextColor(dc, RGB(c->text_fg[0], c->text_fg[1], c->text_fg[2])) == CLR_INVALID);
    gle_warnif(!TextOutW(dc, x, y, text, len));
    gle_warnif(!SelectClipRgn(dc, NULL));
}

#ifndef WITHOUT_TESTS
HWND test_media_open_button(const MediaOverlay* overlay)
{
    app_assert(overlay != NULL);
    return overlay->_open_externally_button;
}

HWND test_media_retry_button(const MediaOverlay* overlay)
{
    app_assert(overlay != NULL);
    return overlay->_retry_button;
}
#endif // !WITHOUT_TESTS
