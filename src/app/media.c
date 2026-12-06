#include "definc.h"
//

#include "media.h"

#include <string.h>

#include "window.h"
#include "render.h"
#include "ui_bar.h"
#include "input.h"
#include "config.h"
#include "util.h"
#include "image.h"
#include "loader.h"
#include "mediatype.h"

/* --------------------------------------------------------------------------
   One media item at a time: its decoded pixels or the reason it has none.

   media_load() runs the handler lifecycle - probe, open (header only), load,
   first frame, close - and keeps the geometry and frame count the handler
   reported. The calling thread drives the decode synchronously, and the result
   is either full-resolution RGBA on the heap or a textual error that the
   composite renders where the media would have been.
   -------------------------------------------------------------------------- */

static Image     g_item;                /* the pixels currently displayed      */
static char*     g_error  = NULL;       /* why the item has no pixels          */
static char*     g_path    = NULL;
static MediaFormat g_format = FMT_UNKNOWN;
static MediaKind   g_kind   = KIND_UNKNOWN;

static const Loader* g_loader  = NULL;  /* the handler that served this item    */
static int         g_frames    = 0;     /* frames the file has: 1 for a still   */
static int         g_loops     = 0;     /* 0 = forever, 1 = once, N = N passes  */

static int       g_rect_x0 = 0, g_rect_y0 = 0;
static int       g_rect_x1 = 0, g_rect_y1 = 0;

static HWND      g_open_btn = NULL;

/* The button is a real window, so a handle is only usable while the window it
   belongs to still exists. */
static void hide_open_button(void)
{
    if (g_open_btn && IsWindow(g_open_btn)) ShowWindow(g_open_btn, SW_HIDE);
}

const char*  media_current_path(void) { return g_path; }
const Image* media_image(void)        { return &g_item; }
const char*  media_error_text(void)   { return error_get(g_error); }
int          media_has_pixels(void)   { return image_is_valid(&g_item); }
MediaFormat  media_format(void)       { return g_format; }
MediaKind    media_kind(void)         { return g_kind; }
HWND         media_open_button(void)  { return g_open_btn; }

int media_is_animated(void)     { return loader_is_animated(g_loader); }
int media_frame_count(void)     { return g_frames; }
int media_loops(void)           { return g_loops; }

void media_image_size(int* w, int* h)
{
    if (w) *w = g_item.w;
    if (h) *h = g_item.h;
}

void media_display_rect(int* x0, int* y0, int* x1, int* y1)
{
    if (x0) *x0 = g_rect_x0;
    if (y0) *y0 = g_rect_y0;
    if (x1) *x1 = g_rect_x1;
    if (y1) *y1 = g_rect_y1;
}

/* A decoder reports its failure in the thread's last-error slot; this module's
   own error slot is where the composite reads it from. */
static void note_decoder_error(const char* fallback)
{
    const char* msg = util_last_error();
    error_set(&g_error, "%s", msg && msg[0] ? msg : fallback);
}

void media_clear(void)
{
    image_free(&g_item);
    error_clear(&g_error);
    error_clear(&g_path);
    g_format = FMT_UNKNOWN;
    g_kind   = KIND_UNKNOWN;
    g_loader = NULL;
    g_frames = 0;
    g_loops  = 0;
    g_rect_x0 = g_rect_y0 = g_rect_x1 = g_rect_y1 = 0;

    hide_open_button();

    ui_bar_media_loaded(0);
    ui_bar_media_animated(0);
}

int media_load(const char* path)
{
    media_clear();

    if (!path || !path[0]) {
        error_set(&g_error, "no media file was given");
        ui_bar_media_loaded(1);
        return 0;
    }

    g_path = heap_strdup(path);

    MediaProbe probe;
    if (!mediatype_probe_file(path, &probe)) {
        error_set(&g_error, "%s", mediatype_error_text(&probe));
        mediatype_probe_free(&probe);
        ui_bar_media_loaded(1);
        return 0;
    }

    g_format = probe.format;
    g_kind   = probe.kind;
    g_loader = loader_for_probe(&probe);

    if (!g_loader) {
        error_set(&g_error, "no media handler covers %s (\"%s\")",
                  mediatype_format_name(probe.format), path);
    } else if (!loader_decoder_ready(g_loader)) {
        error_set(&g_error, "%s has no decoder yet (handler %s)",
                  mediatype_format_name(probe.format), g_loader->name);
    } else {
        LoaderOptions opts;
        opts.stream_frames = config()->stream_animations ? 1 : 0;

        LoaderCtx* ctx = NULL;
        LoaderInfo info;
        memset(&info, 0, sizeof(info));

        LoadStatus st = g_loader->open(path, &probe, &opts, NULL, NULL, &ctx, &info);
        if (st == LOAD_OK) {
            if (g_loader->load) st = g_loader->load(ctx, NULL, NULL, NULL, NULL);
            if (st == LOAD_OK) {
                FrameInfo frame;
                frame.index    = 0;
                frame.delay_ms = 0;
                st = g_loader->first(ctx, &g_item, 1, &frame, NULL, NULL);
            }
            g_loader->close(ctx);
        }

        if (st == LOAD_OK) {
            g_frames = info.frames;
            g_loops  = info.loops;
        } else if (st != LOAD_CANCELLED) {
            note_decoder_error("the decoder produced no pixels");
        }
        /* LOAD_CANCELLED leaves the item empty with no error text: the load was
           stopped on purpose. */
    }

    mediatype_probe_free(&probe);

    ui_bar_media_loaded(1);
    ui_bar_media_animated(media_is_animated());

    return media_has_pixels();
}

/* -------------------------------------------------------------- the error view */

static void ensure_open_button(void)
{
    if (g_open_btn) {
        if (IsWindow(g_open_btn)) return;
        /* The parent window is gone: the handle is dead and its registry entry
           must not keep pointing at it. */
        ui_forget_control("open-externally");
        g_open_btn = NULL;
    }

    HWND parent = window_handle();
    if (!parent) return;

    int cid = ui_control_alloc_id("open-externally");

    g_open_btn = CreateWindowExW(0, L"BUTTON", L"Open Externally",
                                 WS_CHILD | WS_VISIBLE | BS_PUSHBUTTON,
                                 0, 0, 1, 1, parent,
                                 (HMENU)(UINT_PTR)cid, NULL, NULL);
    if (!g_open_btn) {
        util_set_error("could not create the open-externally control (error %lu)",
                       GetLastError());
        return;
    }

    ui_register_control("open-externally", g_open_btn, cid, CMD_OPEN_EXTERNALLY);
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
   fits. Returns the number of lines.

   Termination is structural, and visible in the two loops:

   - Inner loop: every pass either places a whole word, moving `i` to the end of
     a word that has at least one character, or exits. So `i` strictly increases
     and is bounded by `len`.
   - Outer loop: each pass emits one line, and `line_end` is always at least
     `line_start + 1`, so `i` advances by at least one character per pass. `n`
     also increments per pass and is capped by `len`, which is the number of
     lines the array can hold. */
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

static void draw_error_view(HDC dc, unsigned char* stage, int area_w, int area_h)
{
    const Config* c = config();
    int dpi  = (int)window_dpi();
    int pad  = dpi_scale(c->bar_pad, dpi);

    wchar_t* wide = wide_from_utf8(media_error_text());
    if (!wide) return;

    int len = (int)wcslen(wide);
    if (len <= 0) { free(wide); return; }

    /* The font is selected before anything is measured: the wrap, the line
       height and the drawn glyphs have to use the same font. */
    SelectObject(dc, render_text_font());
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
    IntersectClipRect(dc, 0, 0, area_w, area_h);

    for (int i = 0; i < line_count; ++i) {
        int ext = text_width(dc, wide, lines[i].start, lines[i].end);
        int x = (area_w - ext) / 2;
        if (x < 0) x = 0;
        TextOutW(dc, x, block_top + i * (line_h + gap), wide + lines[i].start,
                 lines[i].end - lines[i].start);
    }

    int button_top = block_top + block_h + gap;
    if (button_top + bh > area_h) button_top = area_h - bh;
    if (button_top < 0) button_top = 0;

    ensure_open_button();
    if (g_open_btn && IsWindow(g_open_btn)) {
        SendMessageW(g_open_btn, WM_SETFONT, (WPARAM)render_text_font(), TRUE);
        ShowWindow(g_open_btn, SW_SHOW);
        SetWindowPos(g_open_btn, NULL, (area_w - bw) / 2, button_top, bw, bh, SWP_NOZORDER);
    }

    SelectClipRgn(dc, NULL);

    free(lines);
    free(wide);
}

/* ---------------------------------------------------------------- composite */

static void blit_image(const Image* im, unsigned char* stage, int stage_w,
                       int origin_x, int origin_y, int x0, int y0, int x1, int y1)
{
    for (int y = y0; y < y1; ++y) {
        const unsigned char* src = im->rgba + ((size_t)(y - origin_y) * (size_t)im->w
                                              + (size_t)(x0 - origin_x)) * 4;
        unsigned char* dst = stage + ((size_t)y * (size_t)stage_w + (size_t)x0) * 4;

        for (int x = x0; x < x1; ++x) {
            dst[0] = src[2];      /* BGRA */
            dst[1] = src[1];
            dst[2] = src[0];
            dst[3] = 0xFF;
            src += 4;
            dst += 4;
        }
    }
}

int media_composite(HDC dc, unsigned char* stage, int client_w, int media_bottom)
{
    if (!dc || !stage || client_w <= 0 || media_bottom <= 0) return 0;
    int area_h = media_bottom;

    if (media_has_pixels()) {
        const Image* im = &g_item;

        int origin_x = (client_w - im->w) / 2;
        int origin_y = (area_h - im->h) / 2;

        int x0 = origin_x > 0 ? origin_x : 0;
        int y0 = origin_y > 0 ? origin_y : 0;
        int x1 = origin_x + im->w < client_w ? origin_x + im->w : client_w;
        int y1 = origin_y + im->h < area_h ? origin_y + im->h : area_h;

        if (x1 > x0 && y1 > y0) {
            blit_image(im, stage, client_w, origin_x, origin_y, x0, y0, x1, y1);
            g_rect_x0 = x0; g_rect_y0 = y0;
            g_rect_x1 = x1; g_rect_y1 = y1;
        } else {
            g_rect_x0 = g_rect_y0 = g_rect_x1 = g_rect_y1 = 0;
        }

        hide_open_button();
        return 1;
    }

    if (media_error_text()[0]) {
        draw_error_view(dc, stage, client_w, area_h);
        g_rect_x0 = g_rect_y0 = g_rect_x1 = g_rect_y1 = 0;
        return 1;
    }

    hide_open_button();
    return 0;
}

void media_shutdown(void)
{
    media_clear();
    if (g_open_btn) {
        ui_forget_control("open-externally");
        if (IsWindow(g_open_btn)) DestroyWindow(g_open_btn);
        g_open_btn = NULL;
    }
}
