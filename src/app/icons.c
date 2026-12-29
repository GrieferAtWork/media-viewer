#include "definc.h"

#include "icons.h"

#include <string.h>
#include "config.h"
#include "icon_ids.h"
#include "util.h"

/* --------------------------------------------------------------------------
 * Command glyphs, embedded in the exe as ICON resources (ids from icon_ids.h),
 * each group holding 16..96 px images; icon_image() picks the one that fits the
 * requested square. Ink is in the RGB channels, coverage in the alpha. GDI cannot
 * blend alpha, so icon_draw() copies the destination rectangle into a scratch DIB,
 * mixes the ink and blits back. doc/icons.md.
 * -------------------------------------------------------------------------- */

/* The icon resource id of every command, in enum order - 0 where the command
 * has no glyph (the rename popup, closing the settings dialog). */
static const int g_icon_ids[CMD_COUNT] = {
    0,                       /* CMD_NONE */
    CMD_ICON_PREV,           /* CMD_PREV */
    CMD_ICON_NEXT,           /* CMD_NEXT */
    CMD_ICON_FULLSCREEN,     /* CMD_TOGGLE_FULLSCREEN */
    CMD_ICON_ENTER_FULLSCREEN,/* CMD_ENTER_FULLSCREEN */
    CMD_ICON_EXIT_FULLSCREEN,/* CMD_EXIT_FULLSCREEN */
    CMD_ICON_RENAME,         /* CMD_RENAME */
    CMD_ICON_SHOW_IN_EXPLORER,/* CMD_SHOW_IN_EXPLORER */
    CMD_ICON_ZOOM_CYCLE,     /* CMD_ZOOM_CYCLE */
    CMD_ICON_ZOOM_AUTO,      /* CMD_ZOOM_AUTO */
    CMD_ICON_ZOOM_FIT,       /* CMD_ZOOM_FIT */
    CMD_ICON_ZOOM_FILL,      /* CMD_ZOOM_FILL */
    CMD_ICON_ZOOM_HUNDRED,   /* CMD_ZOOM_HUNDRED */
    CMD_ICON_ZOOM_IN,        /* CMD_ZOOM_IN */
    CMD_ICON_ZOOM_OUT,       /* CMD_ZOOM_OUT */
    CMD_ICON_PAN_LEFT,       /* CMD_PAN_LEFT */
    CMD_ICON_PAN_RIGHT,      /* CMD_PAN_RIGHT */
    CMD_ICON_PAN_UP,         /* CMD_PAN_UP */
    CMD_ICON_PAN_DOWN,       /* CMD_PAN_DOWN */
    CMD_ICON_LAYERS,         /* CMD_LAYERS */
    0,                       /* CMD_RESET_LAYERS */
    0,                       /* CMD_CLOSE_LAYER_MENU */
    0,                       /* CMD_AUTO_SEPARATOR */
    CMD_ICON_PLAY_PAUSE,     /* CMD_PLAY_PAUSE */
    CMD_ICON_PLAY,           /* CMD_PLAY */
    CMD_ICON_PAUSE,          /* CMD_PAUSE */
    CMD_ICON_PREV_FRAME,     /* CMD_PREV_FRAME */
    CMD_ICON_NEXT_FRAME,     /* CMD_NEXT_FRAME */
    CMD_ICON_SEEK_BACK,      /* CMD_SEEK_BACK */
    CMD_ICON_SEEK_FORWARD,   /* CMD_SEEK_FORWARD */
    0,                       /* CMD_TIME_LABEL_MODE */
    CMD_ICON_VOLUME_UP,      /* CMD_VOLUME_UP */
    CMD_ICON_VOLUME_DOWN,    /* CMD_VOLUME_DOWN */
    CMD_ICON_VOLUME_MUTE,    /* CMD_VOLUME_MUTE */
    0,                       /* CMD_RENAME_CONFIRM */
    0,                       /* CMD_RENAME_CANCEL */
    CMD_ICON_SETTINGS,       /* CMD_SETTINGS */
    0,                       /* CMD_SETTINGS_CLOSE */
    CMD_ICON_OPEN_EXTERNALLY,/* CMD_OPEN_EXTERNALLY */
    CMD_ICON_RELOAD,         /* CMD_RELOAD */
    CMD_ICON_COPY_FILENAME,  /* CMD_COPY_FILENAME */
    CMD_ICON_COPY_REFERENCE, /* CMD_COPY_REFERENCE */
    CMD_ICON_MOVE_TO_TRASH,  /* CMD_MOVE_TO_TRASH */
    CMD_ICON_CLOSE,          /* CMD_CLOSE_APP */
    0,                       /* CMD_ABOUT */
    0,                       /* CMD_OPEN_MENU */
};

/* LoadResource returns a pointer into the mapped file, valid for the whole
 * run. One entry per icon resource id, holding the image for the glyph size it
 * was last fetched for. */
typedef struct IconImage {
    const unsigned char* data;        /* BITMAPINFOHEADER followed by the DIB */
    size_t               len;
    int                  size;        /* glyph size this image was chosen for */
    int                  w, h;        /* source image size */
    int                  bits;        /* bits per pixel */
    size_t               stride;      /* bytes per source row */
    size_t               mask_off;    /* offset of the 1-bit AND mask */
    size_t               mask_stride;
} IconImage;

/* --------------------------------------------------------------------------
 * The glyph store: one process-wide singleton holding the image cache and the
 * scratch surface blending shares. `_lock` guards every field below it, so
 * windows painted on different threads take turns. doc/object.md.
 * -------------------------------------------------------------------------- */
typedef struct IconStore {
    SRWLOCK           _lock;                       /* guards every field below */
    IconImage         _images[ICON_ID_MAX + 1];    /* [lock(_lock)] one per icon resource id */
    HDC               _scratch_dc;                 /* [0..1] [owned] [lock(_lock)] the surface glyphs are blended on */
    HBITMAP           _scratch_dib;                /* [0..1] [owned] [lock(_lock)] the bitmap that DC selects */
    unsigned char*    _scratch_bits;               /* [lock(_lock)] [0.._scratch_w * _scratch_h * 4] the DIB pixels */
    int               _scratch_w, _scratch_h;      /* [lock(_lock)] size of the surface */
} IconStore;

static IconStore g_store = { SRWLOCK_INIT };

#define store_lock()   AcquireSRWLockExclusive(&g_store._lock)
#define store_unlock() ReleaseSRWLockExclusive(&g_store._lock)

static int luminance(int r, int g, int b)
{
    return (r * 299 + g * 587 + b * 114) / 1000;
}

/* Fill in the geometry of a loaded image. In an .ico image the header height
 * counts the AND mask rows as well (biHeight = 2 * width). */
static bool parse_image(IconImage* ic)
{
    BITMAPINFOHEADER hdr;
    memcpy(&hdr, ic->data, sizeof(hdr));

    if (hdr.biSize != sizeof(hdr) || hdr.biWidth <= 0 || hdr.biHeight <= 0) return false;

    ic->w    = hdr.biWidth;
    ic->h    = (hdr.biHeight == 2 * ic->w) ? ic->w : hdr.biHeight;
    ic->bits = hdr.biBitCount;
    if (ic->h <= 0 || ic->bits <= 0) return false;

    ic->stride      = ((size_t)ic->bits * (size_t)ic->w + 31) / 32 * 4;
    ic->mask_off    = sizeof(hdr) + ic->stride * (size_t)ic->h;
    ic->mask_stride = ((size_t)ic->w + 31) / 32 * 4;

    if (ic->len < ic->stride * (size_t)ic->h) return false;
    if (ic->bits != 32 && ic->len < ic->mask_off + ic->mask_stride * (size_t)ic->h) return false;
    return true;
}

/* Coverage of one source pixel (0 = empty, 255 = full ink). A 32-bit image
 * carries it in the alpha channel; any other one in the 1-bit AND mask that
 * follows its bitmap (a 0 bit is ink). Both are stored bottom-up. */
static int source_coverage(const IconImage* ic, int x, int y)
{
    if (ic->bits == 32)
        return ic->data[sizeof(BITMAPINFOHEADER) + ic->stride * (size_t)(ic->h - 1 - y)
                        + (size_t)x * 4 + 3];

    const unsigned char* row = ic->data + ic->mask_off + ic->mask_stride * (size_t)(ic->h - 1 - y);
    return ((row[x >> 3] >> (7 - (x & 7))) & 1) ? 0 : 255;
}

/* Area-averaged coverage of the cell (x, y) of a `size` x `size` glyph. */
static int cell_coverage(const IconImage* ic, int x, int y, int size)
{
    int x0 = (int)((long long)x * ic->w / size);
    int x1 = (int)((long long)(x + 1) * ic->w / size);
    if (x1 <= x0) x1 = x0 + 1;
    if (x1 > ic->w) x1 = ic->w;

    int y0 = (int)((long long)y * ic->h / size);
    int y1 = (int)((long long)(y + 1) * ic->h / size);
    if (y1 <= y0) y1 = y0 + 1;
    if (y1 > ic->h) y1 = ic->h;

    long long sum = 0;
    int n = 0;
    for (int sy = y0; sy < y1; ++sy)
        for (int sx = x0; sx < x1; ++sx) {
            sum += source_coverage(ic, sx, sy);
            ++n;
        }
    return (int)((sum + n / 2) / n);
}

/* The image for a command at a glyph size: the system helper picks the group's
 * image best fitting `size`; the data is part of the executable image. The
 * store must be locked by the caller. */
static const IconImage* store_image(IconStore* s, int icon_id, int size)
{
    if (icon_id <= 0 || icon_id > ICON_ID_MAX || size <= 0) return NULL;

    IconImage* ic = &s->_images[icon_id];
    if (ic->data && ic->size == size) return ic;

    HMODULE mod = GetModuleHandle(NULL);
    if (!mod) return NULL;

    HRSRC group = FindResource(mod, MAKEINTRESOURCE(icon_id), RT_GROUP_ICON);
    if (!group) return NULL;

    const unsigned char* dir = (const unsigned char*)LoadResource(mod, group);
    int entry = LookupIconIdFromDirectoryEx((PBYTE)dir, TRUE, size, size, LR_DEFAULTCOLOR);
    if (!entry) return NULL;

    HRSRC image = FindResource(mod, MAKEINTRESOURCE(entry), RT_ICON);
    if (!image) return NULL;

    ic->size = size;
    ic->data = (const unsigned char*)LoadResource(mod, image);
    ic->len  = SizeofResource(mod, image);
    gle_warnif(!ic->len);
    if (!ic->data || !parse_image(ic)) return NULL;

    return ic;
}

/* The application icon: the group under IDI_APP (src/app/res.rc), which Explorer
 * uses for the executable too. LoadImage picks the image nearest `px`; LR_SHARED
 * hands out a system-owned handle, never destroyed. */
HICON app_icon_handle(int px)
{
    if (px <= 0) return NULL;

    HMODULE mod = GetModuleHandleW(NULL);
    if (!mod) return NULL;

    return LoadImageW(mod, MAKEINTRESOURCEW(IDI_APP), IMAGE_ICON, px, px, LR_SHARED);
}

int icon_square_size(int w, int h, int margin_logical, UINT dpi)
{
    int side = (w < h) ? w : h;
    side -= 2 * dpi_scale(margin_logical, dpi);
    return side > 0 ? side : 0;
}

/* The scratch surface, grown when a bigger glyph is drawn. The store must be
 * locked by the caller. */
static unsigned char* store_scratch(IconStore* s, int w, int h)
{
    if (!s->_scratch_dc) s->_scratch_dc = CreateCompatibleDC(NULL);
    if (!s->_scratch_dc) return NULL;
    if (s->_scratch_w >= w && s->_scratch_h >= h) return s->_scratch_bits;

    if (s->_scratch_dib) {
        gle_warnif(!DeleteObject(s->_scratch_dib));
        s->_scratch_dib  = NULL;
        s->_scratch_bits = NULL;
        s->_scratch_w    = 0;
        s->_scratch_h    = 0;
    }

    BITMAPINFO bmi;
    memset(&bmi, 0, sizeof(bmi));
    bmi.bmiHeader.biSize        = sizeof(BITMAPINFOHEADER);
    bmi.bmiHeader.biWidth       = w;
    bmi.bmiHeader.biHeight      = -h;      /* top-down: byte 0 is pixel (0,0) */
    bmi.bmiHeader.biPlanes      = 1;
    bmi.bmiHeader.biBitCount    = 32;
    bmi.bmiHeader.biCompression = BI_RGB;

    s->_scratch_dib = CreateDIBSection(s->_scratch_dc, &bmi, DIB_RGB_COLORS,
                                       (void**)&s->_scratch_bits, NULL, 0);
    if (!s->_scratch_dib) { s->_scratch_bits = NULL; return NULL; }
    gle_warnif(SelectObject(s->_scratch_dc, s->_scratch_dib) == HGDI_ERROR);
    s->_scratch_w = w;
    s->_scratch_h = h;
    return s->_scratch_bits;
}

/* Release the scratch surface. The icon images themselves are part of the
 * executable image and are never freed. Called once, at process exit, when no
 * window paints any more. */
void icons_shutdown(void)
{
    if (g_store._scratch_dib) {
        gle_warnif(SelectObject(g_store._scratch_dc, NULL) == HGDI_ERROR);
        gle_warnif(!DeleteObject(g_store._scratch_dib));
        g_store._scratch_dib  = NULL;
        g_store._scratch_bits = NULL;
        g_store._scratch_w    = 0;
        g_store._scratch_h    = 0;
    }
    if (g_store._scratch_dc) {
        gle_warnif(!DeleteDC(g_store._scratch_dc));
        g_store._scratch_dc = NULL;
    }
}

/* The scratch surface holds at least size*size pixels; `stride` is its width.
 * Mix the ink in wherever the glyph has coverage. */
static void blend_ink(unsigned char* surface, int stride, const IconImage* ic, int size,
                      color_bgr ink)
{
    int ink_b = color_bgr_getb(ink), ink_g = color_bgr_getg(ink), ink_r = color_bgr_getr(ink);
    for (int y = 0; y < size; ++y) {
        for (int x = 0; x < size; ++x) {
            int a = cell_coverage(ic, x, y, size);
            if (!a) continue;

            unsigned char* p = surface + ((size_t)y * (size_t)stride + (size_t)x) * 4;
            p[0] = (unsigned char)(((int)p[0] * (255 - a) + ink_b * a) / 255);
            p[1] = (unsigned char)(((int)p[1] * (255 - a) + ink_g * a) / 255);
            p[2] = (unsigned char)(((int)p[2] * (255 - a) + ink_r * a) / 255);
        }
    }
}

/* Blend a glyph into the `size` x `size` box at (x, y) of `dc`. The store is
 * locked for the whole round trip: the scratch surface is the one shared
 * between threads, so a draw keeps it to itself from the blit in to the blit
 * back out. */
static bool draw_glyph(IconStore* s, HDC dc, int icon_id, int x, int y, int size, color_bgr ink)
{
    const IconImage* ic = store_image(s, icon_id, size);
    unsigned char* surface = store_scratch(s, size, size);
    if (!ic || !surface) return false;

    if (BitBlt(s->_scratch_dc, 0, 0, size, size, dc, x, y, SRCCOPY) != TRUE) return false;
    blend_ink(surface, s->_scratch_w, ic, size, ink);
    return BitBlt(dc, x, y, size, size, s->_scratch_dc, 0, 0, SRCCOPY) == TRUE;
}

bool icon_draw_id(HDC dc, int icon_id, int x, int y, int size, color_bgr ink)
{
    if (!dc || size <= 0) return false;

    store_lock();
    bool ok = draw_glyph(&g_store, dc, icon_id, x, y, size, ink);
    store_unlock();
    return ok;
}

int icon_id_for_command(Command cmd)
{
    if (cmd <= 0 || cmd >= CMD_COUNT) return 0;
    return g_icon_ids[cmd];
}

bool icon_draw(HDC dc, Command cmd, int x, int y, int size, color_bgr ink)
{
    if (cmd <= 0 || cmd >= CMD_COUNT) return false;
    return icon_draw_id(dc, g_icon_ids[cmd], x, y, size, ink);
}

/* The mark of a layer selection that differs from the file's: the disc glyph of
 * CMD_ICON_LAYER_MARK, inked blue. Its disc is tangent to the top and right edges
 * of the 16-unit glyph box, so its centre sits at grid units 11.3, 4.7. */
static const color_bgr k_layer_mark_ink = color_bgr_of(0xD0, 0x6F, 0x2F);

color_bgr icon_layer_mark_ink(void) { return k_layer_mark_ink; }

#ifndef WITHOUT_TESTS
void test_icon_layer_mark_centre(int x, int y, int size, int* cx, int* cy)
{
    if (cx) *cx = x + (113 * size) / 160;
    if (cy) *cy = y + (47 * size) / 160;
}
#endif // !WITHOUT_TESTS

bool icon_draw_layer_mark(HDC dc, int x, int y, int size)
{
    return icon_draw_id(dc, CMD_ICON_LAYER_MARK, x, y, size, k_layer_mark_ink);
}

bool icon_draw_contrast_id(const Config* cfg, HDC dc, int icon_id, int x, int y, int size, int dim)
{
    if (!cfg || !dc || size <= 0) return false;

    store_lock();

    const IconImage* ic = store_image(&g_store, icon_id, size);
    unsigned char* surface = store_scratch(&g_store, size, size);
    if (!ic || !surface) { store_unlock(); return false; }
    if (BitBlt(g_store._scratch_dc, 0, 0, size, size, dc, x, y, SRCCOPY) != TRUE) {
        store_unlock();
        return false;
    }

    long long sum = 0;
    int fr = 0, fg = 0, fb = 0;
    for (int yy = 0; yy < size; ++yy) {
        for (int xx = 0; xx < size; ++xx) {
            const unsigned char* p = surface + ((size_t)yy * (size_t)g_store._scratch_w + (size_t)xx) * 4;
            sum += luminance(p[2], p[1], p[0]);
            fr += p[2];
            fg += p[1];
            fb += p[0];
        }
    }
    int face = (int)(sum / ((size_t)size * (size_t)size));
    const int n = size * size;
    const color_bgr face_cl = color_bgr_of(fb / n, fg / n, fr / n);

    color_bgr ink = (face >= 128) ? cfg->display_bg : cfg->text_fg;

    /* The configured colours belong to the display background and the bar
     * text; when one of them is too close to the face, use the extreme that
     * reads against it. */
    int ink_lum = luminance(color_bgr_getr(ink), color_bgr_getg(ink), color_bgr_getb(ink));
    if (ink_lum - face < 64 && face - ink_lum < 64)
        ink = (face >= 128) ? color_bgr_of(0, 0, 0) : color_bgr_of(255, 255, 255);

    /* A disabled control's ink is dimmed towards its face, as a greyed menu
     * entry is towards the menu background. */
    if (dim > 0) {
        int d = dim > 100 ? 100 : dim;
        ink = color_bgr_of((color_bgr_getb(ink) * (100 - d) + color_bgr_getb(face_cl) * d) / 100,
                           (color_bgr_getg(ink) * (100 - d) + color_bgr_getg(face_cl) * d) / 100,
                           (color_bgr_getr(ink) * (100 - d) + color_bgr_getr(face_cl) * d) / 100);
    }

    blend_ink(surface, g_store._scratch_w, ic, size, ink);
    bool ok = BitBlt(dc, x, y, size, size, g_store._scratch_dc, 0, 0, SRCCOPY) == TRUE;

    store_unlock();
    return ok;
}

bool icon_draw_contrast(const Config* cfg, HDC dc, Command cmd, int x, int y, int size, int dim)
{
    if (cmd <= 0 || cmd >= CMD_COUNT) return false;
    return icon_draw_contrast_id(cfg, dc, g_icon_ids[cmd], x, y, size, dim);
}

/* The glyph of a zoom rule: the four special modes have one each, a level of
 * its own (ZOOM_CUSTOM) carries the custom mark. */
int icon_id_for_zoom_mode(ZoomMode mode)
{
    switch (mode) {
        case ZOOM_AUTO_FIT:  return CMD_ICON_ZOOM_AUTO;
        case ZOOM_FIT:       return CMD_ICON_ZOOM_FIT;
        case ZOOM_FILL:      return CMD_ICON_ZOOM_FILL;
        case ZOOM_HUNDRED:   return CMD_ICON_ZOOM_HUNDRED;
        default:             return CMD_ICON_ZOOM_CUSTOM;
    }
}

#ifndef WITHOUT_TESTS
bool test_icon_mask_id(int icon_id, int size, unsigned char* out)
{
    if (!out) return false;

    store_lock();
    const IconImage* ic = store_image(&g_store, icon_id, size);
    if (!ic) { store_unlock(); return false; }

    for (int y = 0; y < size; ++y)
        for (int x = 0; x < size; ++x)
            out[(size_t)y * size + x] = (unsigned char)cell_coverage(ic, x, y, size);

    store_unlock();
    return true;
}

bool test_icon_mask(Command cmd, int size, unsigned char* out)
{
    if (cmd <= 0 || cmd >= CMD_COUNT) return false;
    return test_icon_mask_id(g_icon_ids[cmd], size, out);
}
#endif // !WITHOUT_TESTS
