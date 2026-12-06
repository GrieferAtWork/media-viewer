#include "definc.h"

#include "thumbcache.h"

#define COBJMACROS
#include <windows.h>
#include <shobjidl.h>    /* IShellItem, SHCreateItemFromParsingName */
#include <thumbcache.h>  /* IThumbnailCache, LocalThumbnailCache, ISharedBitmap */

#include <string.h>

#include "config.h"
#include "image.h"
#include "stubs.h"
#include "util.h"

/* --------------------------------------------------------------------------
   The shell's own thumbnail store: `IThumbnailCache` on the local cache. The
   cache is only consulted, never asked to produce anything, so a file nobody
   has ever thumbnailled yields nothing. A loader thread holds its COM (STA)
   context through the flag it passes in and ends it with
   thumbcache_thread_release() before the thread exits.
   -------------------------------------------------------------------------- */

/* 1024 is the largest size GetThumbnail accepts. No snap or scale flag is set,
   so the bitmap handed back is the cached entry at its own size: the biggest
   one the cache holds for the file. */
#define THUMBCACHE_REQUEST_SIZE 1024

/* A bitmap is only worth showing when it has more than a couple of pixels. */
#define THUMBCACHE_MIN_SIDE 4

static bool sta_ready(bool* sta)
{
    if (*sta) return true;
    if (FAILED(CoInitializeEx(NULL, COINIT_APARTMENTTHREADED))) return false;
    *sta = true;
    return true;
}

/* Copy `hbm` into a BGRA buffer. The handle is never deleted: it may live in
   shared memory. `alpha` says whether the bitmap carries a real alpha channel. */
static bool bitmap_to_image(HBITMAP hbm, WTS_ALPHATYPE alpha, Image* out)
{
    app_assert(out != NULL);

    BITMAP bm;
    if (!hbm || !GetObjectW(hbm, sizeof(bm), &bm)) return false;

    int w = bm.bmWidth;
    int h = bm.bmHeight;
    if (h < 0) h = -h;                    /* bottom-up DIB */
    if (w < THUMBCACHE_MIN_SIDE || h < THUMBCACHE_MIN_SIDE) return false;

    BITMAPINFO bi;
    memset(&bi, 0, sizeof(bi));
    bi.bmiHeader.biSize        = sizeof(BITMAPINFOHEADER);
    bi.bmiHeader.biWidth       = w;
    bi.bmiHeader.biHeight      = -h;      /* top-down: row 0 is the first row */
    bi.bmiHeader.biPlanes      = 1;
    bi.bmiHeader.biBitCount    = 32;
    bi.bmiHeader.biCompression = BI_RGB;

    size_t count = (size_t)w * (size_t)h * 4;
    unsigned char* px = (unsigned char*)heap_alloc_zero(count);
    if (!px) return false;

    HDC dc = CreateCompatibleDC(NULL);
    long rows = dc ? GetDIBits(dc, hbm, 0, (UINT)h, px, &bi, DIB_RGB_COLORS) : 0;
    if (dc) DeleteDC(dc);

    if (rows == 0) { free(px); return false; }

    /* A bitmap without an alpha channel arrives with every alpha byte zero. */
    if (alpha != WTSAT_ARGB)
        for (size_t i = 3; i < count; i += 4) px[i] = 255;

    return image_set(out, w, h, px);      /* takes ownership of px */
}

bool thumbcache_lookup(const char* path, bool* sta, Image* out)
{
    app_assert(path != NULL);
    app_assert(sta != NULL);
    app_assert(out != NULL);

    image_init(out);

    /* The cache holds what Explorer stored on this machine: not reproducible
       under the self-test suite. */
    if (stubs_active()) return false;

    config_lock();
    bool enabled = config()->shell_thumbnail_cache;
    config_unlock();
    if (!enabled) return false;

    if (!sta_ready(sta)) return false;

    wchar_t* wide = wide_from_utf8(path);
    if (!wide) return false;

    IShellItem* item = NULL;
    if (FAILED(SHCreateItemFromParsingName(wide, NULL, &IID_IShellItem, (void**)&item)) || !item) {
        free(wide);
        return false;
    }

    IThumbnailCache* cache = NULL;
    if (FAILED(CoCreateInstance(&CLSID_LocalThumbnailCache, NULL, CLSCTX_INPROC_SERVER,
                               &IID_IThumbnailCache, (void**)&cache)) || !cache) {
        IShellItem_Release(item);
        free(wide);
        return false;
    }

    ISharedBitmap* shared = NULL;
    HBITMAP hbm = NULL;
    WTS_ALPHATYPE alpha = WTSAT_UNKNOWN;
    bool got = false;

    perf_span(cache_span);
    HRESULT hr = IThumbnailCache_GetThumbnail(cache, item, THUMBCACHE_REQUEST_SIZE,
                                             WTS_INCACHEONLY, &shared, NULL, NULL);
    perf_span_end(cache_span, "thumbnail cache for \"%s\": hr 0x%08lx",
                  path, (unsigned long)hr);

    if (hr == S_OK && shared &&
        SUCCEEDED(ISharedBitmap_GetSharedBitmap(shared, &hbm)) && hbm) {
        ISharedBitmap_GetFormat(shared, &alpha);
        got = bitmap_to_image(hbm, alpha, out);
    }

    if (shared) ISharedBitmap_Release(shared);
    IThumbnailCache_Release(cache);
    IShellItem_Release(item);
    free(wide);
    return got;
}

void thumbcache_thread_release(bool* sta)
{
    app_assert(sta != NULL);
    if (*sta) {
        CoUninitialize();
        *sta = false;
    }
}
