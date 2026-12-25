#include "definc.h"
#include "application_windows.h"

#include "vieworder_explorer.h"

#include <windows.h>
#include <shobjidl.h>   /* IShellBrowser, IShellView, IServiceProvider, IDataObject */
#include <exdisp.h>     /* IShellWindows, IWebBrowser2, CLSID_ShellWindows */
#include <shlguid.h>    /* SID_STopLevelBrowser */
#include <shlobj.h>     /* CIDA, CFSTR_SHELLIDLIST, ILCombine, SHGetPathFromIDListEx */
#include <string.h>

#include "vieworder.h"
#include "window.h"   /* window_config */
#include "util.h"

/* --------------------------------------------------------------------------
   The view-order as Explorer shows it, read with SVGIO_FLAG_VIEWORDER. The view
   owning the launched file is found from the foreground window's selection, then
   any Explorer window's selection, then any Explorer window's contents. Item PIDLs
   are relative to element 0 (the shown folder), so two items match when their PIDLs
   are equal or resolve to the same path - search views are virtual folders.
   doc/vieworder.md.
   -------------------------------------------------------------------------- */

/* Every IDList array is read in view order. */
#define VIEW_FLAGS(f) ((UINT)(f) | (SVGIO_FLAG_VIEWORDER))

/* DLLs the shell calls here pull in: loaded before the work, released after it. */
static const char* preload_dlls[] = {
    "Windows.System.Launcher.dll",   /* GetDisplayName's path lookups */
};

typedef struct PreloadedDlls {
    HMODULE dlls[countof(preload_dlls)];   /* [0..1] [owned] the dlls this walk needs */
} PreloadedDlls;

/* The system directory, asked of the OS, heap allocated. */
static wchar_t* heap_system_directory(void)
{
    size_t cap = 64;
    while (true) {
        wchar_t* dir = (wchar_t*)heap_alloc(cap * sizeof(wchar_t));
        if (!dir) return NULL;
        DWORD len = GetSystemDirectoryW(dir, (UINT)cap);
        if (len > 0 && len < cap) return dir;   /* the path fit */
        free(dir);
        cap *= 2;
    }
}

static void preloaded_dlls_init(PreloadedDlls* out)
{
    wchar_t* sysdir = heap_system_directory();

    for (size_t i = 0; i < countof(preload_dlls); ++i) {
        out->dlls[i] = NULL;
        if (!sysdir) continue;

        char* sysdir_utf8 = heap_dup_w(sysdir);
        char* joined      = heap_join_path(sysdir_utf8, preload_dlls[i]);
        wchar_t* path     = wide_from_utf8(joined);
        out->dlls[i]      = LoadLibraryW(path);
        free(path);
        free(joined);
        free(sysdir_utf8);
    }

    free(sysdir);
}

static void preloaded_dlls_release(PreloadedDlls* in)
{
    for (size_t i = 0; i < sizeof(in->dlls) / sizeof(in->dlls[0]); ++i)
        if (in->dlls[i]) gle_warnif(!FreeLibrary(in->dlls[i]));
}

/* The two callbacks a walk carries: where a kept entry goes, and whether the
   walk is still wanted. Checked before every Explorer window and every item. */
typedef struct Walk {
    VoOrderSink   sink;        void* sink_ctx;
    VoCancelCheck cancelled;   void* cancel_ctx;
} Walk;

static bool walk_stopped(const Walk* w) { return w->cancelled(w->cancel_ctx); }

/* One Explorer window: its shell browser, its active view and its window.
   Always created and released in the same scope, so only one context is
   ever live. */
typedef struct WinCtx {
    HWND           hwnd;      /* [0..1] the Explorer window */
    IShellBrowser* browser;   /* [0..1] [owned] released with the context */
    IShellView*    view;      /* [0..1] [owned] likewise */
} WinCtx;

/* ------------------------------------------------------- the window context */

static bool make_context(IShellWindows* windows, long index, WinCtx* ctx)
{
    memset(ctx, 0, sizeof(*ctx));

    VARIANT i;
    memset(&i, 0, sizeof(i));    /* VT_EMPTY, then set the index */
    i.vt   = VT_I4;
    i.lVal = index;

    IDispatch* disp = NULL;
    if (FAILED(windows->lpVtbl->Item(windows, i, &disp)) || !disp) return false;

    IServiceProvider* provider = NULL;
    IShellBrowser* browser     = NULL;
    if (FAILED(disp->lpVtbl->QueryInterface(disp, &IID_IServiceProvider,
                                           (void**)&provider)) || !provider) {
        disp->lpVtbl->Release(disp);
        return false;
    }
    HRESULT hr = provider->lpVtbl->QueryService(provider, &SID_STopLevelBrowser,
                                               &IID_IShellBrowser, (void**)&browser);
    provider->lpVtbl->Release(provider);
    if (FAILED(hr) || !browser) {
        disp->lpVtbl->Release(disp);
        return false;
    }

    IShellView* view = NULL;
    if (FAILED(browser->lpVtbl->QueryActiveShellView(browser, &view)) || !view) {
        browser->lpVtbl->Release(browser);
        disp->lpVtbl->Release(disp);
        return false;
    }

    /* The HWND comes from the IWebBrowser2 side; the view's own window is the
       fallback. */
    HWND hwnd = NULL;
    IWebBrowser2* browser2 = NULL;
    if (SUCCEEDED(disp->lpVtbl->QueryInterface(disp, &IID_IWebBrowser2,
                                               (void**)&browser2)) && browser2) {
        SHANDLE_PTR raw = 0;
        if (SUCCEEDED(browser2->lpVtbl->get_HWND(browser2, &raw)) && raw)
            hwnd = (HWND)(UINT_PTR)raw;
        browser2->lpVtbl->Release(browser2);
    }
    if (!hwnd) view->lpVtbl->GetWindow(view, &hwnd);

    ctx->hwnd    = hwnd;
    ctx->browser = browser;
    ctx->view    = view;

    disp->lpVtbl->Release(disp);
    return true;
}

static void release_context(WinCtx* ctx)
{
    if (ctx->view)   ctx->view->lpVtbl->Release(ctx->view);
    if (ctx->browser) ctx->browser->lpVtbl->Release(ctx->browser);
    memset(ctx, 0, sizeof(*ctx));
}

/* ---------------------------------------------------------- PIDL / CIDA help */

/* Element `i` of a Shell IDList Array: aoffset[0] is the folder itself, the
   items are relative to it. */
static PCIDLIST_ABSOLUTE cida_pidl(LPIDA cida, UINT i)
{
    return (PCIDLIST_ABSOLUTE)((const BYTE*)cida + cida->aoffset[i]);
}

/* The filesystem path of a PIDL as heap-allocated UTF-8, NULL for a namespace
   item such as the search folder of a search-results view. */
static char* pidl_path(PCIDLIST_ABSOLUTE pidl)
{
    if (!pidl) return NULL;

    IShellItem* item = NULL;
    if (FAILED(SHCreateItemFromIDList(pidl, &IID_IShellItem, (void**)&item)) || !item)
        return NULL;

    char* utf8 = NULL;
    PWSTR path = NULL;
    if (SUCCEEDED(item->lpVtbl->GetDisplayName(item, SIGDN_FILESYSPATH, &path)) && path) {
        utf8 = heap_dup_w(path);
        CoTaskMemFree(path);
    }
    item->lpVtbl->Release(item);
    return utf8;
}

/* The launched file's path, resolved once and then compared with an item: in a
   search-results view an item is not equal to the PIDL SHParseDisplayName
   produces for the same file, so their paths are compared instead. */
static bool path_is_target(PCIDLIST_ABSOLUTE pidl, const char* target_path)
{
    if (!pidl || !target_path) return false;
    char* path = pidl_path(pidl);
    bool same = path && _stricmp(path, target_path) == 0;
    free(path);
    return same;
}

/* Is this view item the file we are looking for? */
static bool item_is_target(PCIDLIST_ABSOLUTE folder, PCIDLIST_ABSOLUTE pidl,
                           PCIDLIST_ABSOLUTE target, const char* target_path)
{
    PIDLIST_ABSOLUTE combined = ILCombine((PIDLIST_ABSOLUTE)folder,
                                         (PIDLIST_RELATIVE)pidl);
    bool eq = combined && (ILIsEqual(combined, target) ||
                           path_is_target(combined, target_path));
    if (combined) ILFree(combined);
    return eq;
}

static void free_cida(STGMEDIUM* medium, LPIDA cida)
{
    if (cida) gle_warnif(!GlobalUnlock(medium->hGlobal));
    ReleaseStgMedium(medium);
}

/* Read one Shell IDList Array from a view (SVGIO_SELECTION, SVGIO_ALLVIEW, ...).
   On success *cida points into the locked HGLOBAL; the caller frees it. */
static bool load_cida(IShellView* view, UINT flags, STGMEDIUM* medium, LPIDA* cida)
{
    ZeroMemory(medium, sizeof(*medium));   /* safe to release even on failure */
    *cida = NULL;

    IDataObject* data = NULL;
    if (FAILED(view->lpVtbl->GetItemObject(view, flags, &IID_IDataObject,
                                          (void**)&data)) || !data)
        return false;

    unsigned long id = RegisterClipboardFormatA(CFSTR_SHELLIDLIST);
    gle_warnif(!id);

    FORMATETC fmt;
    fmt.cfFormat = (CLIPFORMAT)id; /* CF_IDLIST */
    fmt.ptd      = NULL;
    fmt.dwAspect = DVASPECT_CONTENT;
    fmt.lindex   = -1;
    fmt.tymed    = TYMED_HGLOBAL;

    HRESULT hr = data->lpVtbl->GetData(data, &fmt, medium);
    data->lpVtbl->Release(data);
    if (FAILED(hr)) return false;

    LPIDA c = (medium->tymed == TYMED_HGLOBAL && medium->hGlobal)
              ? (LPIDA)GlobalLock(medium->hGlobal) : NULL;
    SIZE_T bytes = GlobalSize(medium->hGlobal);
    if (!c || bytes < sizeof(CIDA) || c->cidl < 1 ||
        c->cidl > (UINT)(bytes / 4)) {
        free_cida(medium, c);
        return false;
    }

    *cida = c;
    return true;
}

/* Does this IDList array contain the file we are looking for? */
static bool cida_contains(LPIDA cida, SIZE_T bytes, PCIDLIST_ABSOLUTE target,
                          const char* target_path, const Walk* walk)
{
    PCIDLIST_ABSOLUTE folder = cida_pidl(cida, 0);

    for (UINT i = 1; i <= cida->cidl; ++i) {
        if (walk_stopped(walk)) return false;
        if (cida->aoffset[i] + 4 > bytes) break;         /* truncated array */
        if (item_is_target(folder, cida_pidl(cida, i), target, target_path))
            return true;
    }
    return false;
}

/* Does the view contain the file, looked up under `flags` (selection or all)? */
static bool view_contains(IShellView* view, UINT flags,
                          PCIDLIST_ABSOLUTE target, const char* target_path,
                          const Walk* walk)
{
    STGMEDIUM medium;
    LPIDA cida;
    if (!load_cida(view, flags, &medium, &cida)) return false;
    bool hit = cida_contains(cida, GlobalSize(medium.hGlobal), target, target_path, walk);
    free_cida(&medium, cida);
    return hit;
}

/* Walk every Explorer window (or just `only_hwnd` when set) and test each with
   view_contains. The first match stays loaded in *out; the others are released, so
   only one context is ever alive. */
static bool find_window(IShellWindows* windows, HWND only_hwnd,
                        PCIDLIST_ABSOLUTE target, const char* target_path,
                        UINT flags, const Walk* walk, WinCtx* out)
{
    long total = 0;
    windows->lpVtbl->get_Count(windows, &total);

    for (long i = 0; i < total; ++i) {
        if (walk_stopped(walk)) return false;

        WinCtx ctx;
        if (!make_context(windows, i, &ctx)) continue;

        if ((!only_hwnd || ctx.hwnd == only_hwnd) &&
            view_contains(ctx.view, flags, target, target_path, walk)) {
            *out = ctx;
            return true;
        }
        release_context(&ctx);
    }
    return false;
}

/* Turn a path into an absolute PIDL. Fallback: make it absolute against the
   current directory and parse it again. */
static PIDLIST_ABSOLUTE parse_path(const char* path)
{
    if (!path) return NULL;

    wchar_t* wide = wide_from_utf8(path);
    if (!wide) return NULL;

    PIDLIST_ABSOLUTE pidl = NULL;
    if (FAILED(SHParseDisplayName(wide, NULL, &pidl, 0, NULL)) || !pidl) {
        char* absolute = heap_absolute_path(path);
        wchar_t* wide2 = absolute ? wide_from_utf8(absolute) : NULL;
        free(absolute);
        if (wide2) {
            if (FAILED(SHParseDisplayName(wide2, NULL, &pidl, 0, NULL)) || !pidl) pidl = NULL;
            free(wide2);
        }
    }
    free(wide);
    return pidl;
}

/* The context of the Explorer window `wanted`, or false when it is gone. */
static bool context_of_window(IShellWindows* windows, HWND wanted, WinCtx* out)
{
    long total = 0;
    windows->lpVtbl->get_Count(windows, &total);

    for (long i = 0; i < total; ++i) {
        WinCtx ctx;
        if (!make_context(windows, i, &ctx)) continue;
        if (ctx.hwnd == wanted) { *out = ctx; return true; }
        release_context(&ctx);
    }
    return false;
}

/* Show `window` again when it is minimized: SetForegroundWindow does not
   un-minimize it, and a minimized view does not scroll. false when the window
   was not minimized or its placement cannot be read. */
static bool restore_if_minimized(HWND window)
{
    if (!app_IsWindow(mainthread_try_getapp(), window)) return false;

    WINDOWPLACEMENT place;
    memset(&place, 0, sizeof(place));
    place.length = sizeof(place);
    if (!app_GetWindowPlacement(mainthread_try_getapp(), window, &place)) return false;
    if (place.showCmd != SW_SHOWMINIMIZED && place.showCmd != SW_SHOWMINNOACTIVE)
        return false;

    app_ShowWindow(mainthread_try_getapp(), window, SW_RESTORE);
    return app_GetWindowPlacement(mainthread_try_getapp(), window, &place) &&
           place.showCmd != SW_SHOWMINIMIZED &&
           place.showCmd != SW_SHOWMINNOACTIVE;
}

/* Select one item of the view of `window`. The window is restored from a
   minimized state before the item is selected. The PIDL is cloned first: both
   routes hand over a pointer into a buffer this module releases right after the
   call. SVSI_DESELECTOTHERS clears the previous selection. */
static bool select_item(IShellView* view, HWND window, PCUITEMID_CHILD item)
{
    if (!item) return false;
    restore_if_minimized(window);

    PIDLIST_RELATIVE rel = ILClone((PIDLIST_RELATIVE)item);
    if (!rel) return false;

    bool selected = SUCCEEDED(view->lpVtbl->SelectItem(
        view, rel, (SVSIF)(SVSI_SELECT | SVSI_FOCUSED |
                           SVSI_DESELECTOTHERS | SVSI_ENSUREVISIBLE)));

    ILFree(rel);
    return selected;
}

/* Fast path: works when the target's parsed PIDL is a direct child of
   the folder the view is showing (normal filesystem folders). */
static bool select_via_folder(IShellView* view, HWND window,
                              PCIDLIST_ABSOLUTE target)
{
    PIDLIST_ABSOLUTE folder = NULL;
    bool got_folder = false;

    /* Preferred: ask the view for its IFolderView, then its folder. */
    IFolderView* fv = NULL;
    if (SUCCEEDED(view->lpVtbl->QueryInterface(
            view, &IID_IFolderView, (void**)&fv)) && fv) {
        IShellFolder* sf = NULL;
        if (SUCCEEDED(fv->lpVtbl->GetFolder(fv, &IID_IShellFolder, (void**)&sf)) && sf) {
            got_folder = SUCCEEDED(SHGetIDListFromObject((IUnknown*)sf, &folder));
            sf->lpVtbl->Release(sf);
        }
        fv->lpVtbl->Release(fv);
    }

    /* Fallback: the shell's own view objects can hand us their folder
       PIDL directly. */
    if (!got_folder && SUCCEEDED(SHGetIDListFromObject((IUnknown*)view, &folder)))
        got_folder = true;

    if (!got_folder || !folder)
        return false;

    bool selected = false;
    PCUIDLIST_RELATIVE child = ILFindChild(folder, target);
    if (child) selected = select_item(view, window, (PCUITEMID_CHILD)child);
    ILFree(folder);
    return selected;
}

static bool select_via_cida(IShellView* view, HWND window,
                            PCIDLIST_ABSOLUTE target, const char* target_path)
{
    STGMEDIUM medium;
    LPIDA cida;
    if (!load_cida(view, VIEW_FLAGS(SVGIO_ALLVIEW), &medium, &cida))
        return false;

    SIZE_T bytes = GlobalSize(medium.hGlobal);
    PCIDLIST_ABSOLUTE folder = cida_pidl(cida, 0);

    bool selected = false;
    for (UINT i = 1; i <= cida->cidl && !selected; ++i) {
        if (cida->aoffset[i] + 4 > bytes) break;
        PCUITEMID_CHILD child = (PCUITEMID_CHILD)cida_pidl(cida, i);
        if (item_is_target(folder, (PCIDLIST_ABSOLUTE)child, target, target_path))
            selected = select_item(view, window, child);
    }
    free_cida(&medium, cida);
    return selected;
}

/* Select `file` in the view `view_window` and bring it to the front; a
   minimized view is restored before the item is selected. The child
   PIDL comes from the view's folder when the file is a direct child, otherwise
   from the view's own IDList array - the view is the one being asked. */
bool vo_explorer_select(HWND view_window, const char* file)
{
    if (!view_window || !file || !app_IsWindow(mainthread_try_getapp(), view_window)) return false;

    if (FAILED(CoInitializeEx(NULL, COINIT_APARTMENTTHREADED))) return false;

    PreloadedDlls dlls;
    preloaded_dlls_init(&dlls);

    PIDLIST_ABSOLUTE target = parse_path(file);
    if (!target) {
        preloaded_dlls_release(&dlls);
        CoUninitialize();
        return false;
    }
    char* target_path = pidl_path(target);

    IShellWindows* windows = NULL;
    if (FAILED(CoCreateInstance(&CLSID_ShellWindows, NULL, CLSCTX_ALL,
                               &IID_IShellWindows, (void**)&windows)) || !windows) {
        free(target_path);
        ILFree(target);
        preloaded_dlls_release(&dlls);
        CoUninitialize();
        return false;
    }

    WinCtx ctx;
    memset(&ctx, 0, sizeof(ctx));
    bool selected = false;

    if (context_of_window(windows, view_window, &ctx)) {
        /* Try the cheap route first; it bails out in O(1) when the view's
           folder isn't the target's parent (e.g. search results). */
        selected = select_via_folder(ctx.view, ctx.hwnd, target);
        if (!selected) selected = select_via_cida(ctx.view, ctx.hwnd, target, target_path);
        if (selected) gle_warnif(!app_SetForegroundWindow(mainthread_try_getapp(), ctx.hwnd));
        release_context(&ctx);
    }

    windows->lpVtbl->Release(windows);
    free(target_path);
    ILFree(target);
    preloaded_dlls_release(&dlls);
    CoUninitialize();
    return selected;
}

/* Hand every entry of the view that passes the name filter to the walk's sink,
   in view order. The launched file is kept whatever its name. */
static bool publish_view_order(const Config* cfg, const WinCtx* ctx,
                               const char* target_path, const Walk* walk)
{
    STGMEDIUM medium;
    LPIDA cida;
    if (!load_cida(ctx->view, VIEW_FLAGS(SVGIO_ALLVIEW), &medium, &cida))
        return false;

    SIZE_T bytes = GlobalSize(medium.hGlobal);
    PCIDLIST_ABSOLUTE folder = cida_pidl(cida, 0);

    bool appended = false;

    for (UINT i = 1; i <= cida->cidl; ++i) {
        if (walk_stopped(walk)) break;

        SIZE_T off = cida->aoffset[i];
        if (off + 4 > bytes) break;                     /* truncated array */

        PCIDLIST_ABSOLUTE pidl = cida_pidl(cida, i);
        PIDLIST_ABSOLUTE absolute = ILIsEqual(folder, pidl)
                                    ? (PIDLIST_ABSOLUTE)pidl
                                    : ILCombine((PIDLIST_ABSOLUTE)folder,
                                               (PIDLIST_RELATIVE)pidl);

        char* path = pidl_path(absolute);   /* NULL for namespace items */
        if (path) {
            if (vo_name_matches((Config*)cfg, path_basename(path)) ||
                (target_path && _stricmp(path, target_path) == 0)) {
                walk->sink(path, walk->sink_ctx);
                appended = true;
            }
            free(path);
        }
        if (absolute && absolute != pidl) ILFree(absolute);
    }

    free_cida(&medium, cida);
    return appended;
}

bool vo_explorer_order(Config* cfg, const char* initial_path, HWND foreground_window,
                       VoOrderSink sink, void* sink_ctx,
                       VoCancelCheck cancelled, void* cancelled_ctx,
                       VoOriginSink origin, void* origin_ctx)
{
    Walk walk;
    walk.sink         = sink;
    walk.sink_ctx     = sink_ctx;
    walk.cancelled    = cancelled;
    walk.cancel_ctx   = cancelled_ctx;

    PreloadedDlls dlls;
    preloaded_dlls_init(&dlls);

    PIDLIST_ABSOLUTE target = parse_path(initial_path);
    bool found = false;

    if (target) {
        /* Resolved once: every item that is not PIDL-equal to the target is
           compared against this path instead of re-resolving the target. */
        char* target_path = pidl_path(target);

        IShellWindows* windows = NULL;
        if (SUCCEEDED(CoCreateInstance(&CLSID_ShellWindows, NULL, CLSCTX_ALL,
                                       &IID_IShellWindows, (void**)&windows)) && windows) {
            /* The search ladder: foreground selection, then any selection, then
               any view's contents. The context found here is the one the listing
               reuses. */
            const struct {
                UINT  flags;
                HWND  only_hwnd;    /* NULL = any Explorer window */
            } ladder[] = {
                { VIEW_FLAGS(SVGIO_SELECTION), foreground_window },
                { VIEW_FLAGS(SVGIO_SELECTION), NULL },
                { VIEW_FLAGS(SVGIO_ALLVIEW),   NULL },
            };

            WinCtx ctx;
            memset(&ctx, 0, sizeof(ctx));

            for (size_t s = 0; s < countof(ladder); ++s) {
                if (find_window(windows, ladder[s].only_hwnd, target,
                                target_path, ladder[s].flags, &walk, &ctx))
                    break;
                memset(&ctx, 0, sizeof(ctx));
            }

            if (ctx.view) {
                /* The view - not a folder: a view may be a virtual search folder
                   with no directory anyone can open. */
                origin(ctx.hwnd, origin_ctx);
                found = publish_view_order(cfg, &ctx, target_path, &walk);
                release_context(&ctx);
            }

            windows->lpVtbl->Release(windows);
        }
        free(target_path);
        ILFree(target);
    }

    preloaded_dlls_release(&dlls);
    return found;
}

#ifndef WITHOUT_TESTS
/* Self-test seam for the restore step select_item performs. */
bool test_vo_explorer_restore(HWND window)
{
    return restore_if_minimized(window);
}
#endif // !WITHOUT_TESTS
