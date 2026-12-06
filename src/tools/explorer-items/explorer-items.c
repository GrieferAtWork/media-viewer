/*
 * explorer-items.c  (plain C, no C++)
 *
 * MODE 1 - no arguments:
 *   Print every open Explorer window: its title and the items its view shows,
 *   in the order the view shows them (SVGIO_ALLVIEW | SVGIO_FLAG_VIEWORDER).
 *
 * MODE 2 - one or more file arguments:
 *   For EACH argument, find the Explorer window that is showing it and list
 *   that window's view, highlighting the file being looked for.  The search
 *   ladder from notes-find-explorer-parent.txt:
 *     1. the FOREGROUND window - is the file in its selection?
 *     2. any Explorer window    - is the file in its selection? (every
 *        selected item is checked, not just the first)
 *     3. any Explorer window    - does its view contain the file?
 *   If nothing matches, an error is printed with the original argument.
 *   The context built while searching is the one reused for the listing, so at
 *   most one window context is ever live.
 *
 *   Matching is not just ILIsEqual.  A search-results window ("*.txt - Search
 *   Results in ...") is a virtual folder: its IDList array's element 0 is the
 *   search folder (it has no filesystem path) and its item PIDLs are relative
 *   to that virtual folder.  Combining them with ILCombine produces a PIDL
 *   that SHGetPathFromIDListEx resolves to the real file, but it is NOT equal
 *   to the PIDL SHParseDisplayName gives for the same file, so a plain
 *   ILIsEqual test would report "not found".  An item therefore matches when
 *   the PIDLs are equal or when both resolve to the same filesystem path.
 *
 * Build:
 *   call D:\vs2022\ide\VC\Auxiliary\Build\vcvars64.bat
 *   cl /W3 /TC /DUNICODE /D_UNICODE explorer-items.c /link ole32.lib user32.lib shell32.lib
 */

#include <windows.h>
#include <stdio.h>
#include <string.h>
#include <stdbool.h>

#include <shobjidl.h>   /* IShellBrowser, IShellView, IServiceProvider, IDataObject */
#include <exdisp.h>     /* IShellWindows, IWebBrowser2, CLSID_ShellWindows           */
#include <shlguid.h>    /* SID_STopLevelBrowser                                      */
#include <shlobj.h>     /* CIDA, CFSTR_SHELLIDLIST, SHGetPathFromIDListEx, ILCombine */

/* Number of elements in a fixed array. */
#define N_ELEMENTS(a) (sizeof(a) / sizeof((a)[0]))

/* Every IDList array we read is requested in view order. */
#define VIEW_FLAGS(f) ((UINT)(f) | (SVGIO_FLAG_VIEWORDER))

/* One Explorer window: its shell browser, its active view and its title.
 * Always created and released in the same scope, so only one is ever live. */
typedef struct {
    HWND           hwnd;
    wchar_t        title[256];
    IShellBrowser *browser;
    IShellView    *view;
} WinCtx;

/* ------------------------------------------------------- the window context    */

/* Build the shell context of shell window `index`. Returns false (nothing to
 * release) when that entry is not an Explorer window. */
static bool make_context(IShellWindows *windows, long index, WinCtx *ctx)
{
    memset(ctx, 0, sizeof(*ctx));

    VARIANT i;
    memset(&i, 0, sizeof(i));   /* VT_EMPTY, then set the index */
    i.vt   = VT_I4;
    i.lVal = index;

    IDispatch *disp = NULL;
    if (FAILED(windows->lpVtbl->Item(windows, i, &disp)) || !disp)
        return false;

    /* Ask the shell object for its top-level browser service. */
    IShellBrowser *browser = NULL;
    IServiceProvider *prov = NULL;
    if (FAILED(disp->lpVtbl->QueryInterface(disp, &IID_IServiceProvider,
                                           (void **)&prov)) || !prov) {
        disp->lpVtbl->Release(disp);
        return false;
    }
    HRESULT hr = prov->lpVtbl->QueryService(prov, &SID_STopLevelBrowser,
                                    &IID_IShellBrowser, (void **)&browser);
    prov->lpVtbl->Release(prov);
    if (FAILED(hr) || !browser) {
        disp->lpVtbl->Release(disp);
        return false;
    }

    IShellView *view = NULL;
    if (FAILED(browser->lpVtbl->QueryActiveShellView(browser, &view)) || !view) {
        browser->lpVtbl->Release(browser);
        disp->lpVtbl->Release(disp);
        return false;
    }

    /* The HWND comes from the IWebBrowser2 side; the view's own window is the
     * fallback. */
    HWND hwnd = NULL;
    IWebBrowser2 *browser2 = NULL;
    if (SUCCEEDED(disp->lpVtbl->QueryInterface(disp, &IID_IWebBrowser2,
                                               (void **)&browser2)) && browser2) {
        SHANDLE_PTR raw = 0;
        if (SUCCEEDED(browser2->lpVtbl->get_HWND(browser2, &raw)) && raw)
            hwnd = (HWND)(UINT_PTR)raw;
        browser2->lpVtbl->Release(browser2);
    }
    if (!hwnd)
        view->lpVtbl->GetWindow(view, &hwnd);

    ctx->hwnd    = hwnd;
    ctx->browser = browser;
    ctx->view    = view;
    ctx->title[0] = 0;
    if (hwnd)
        GetWindowTextW(hwnd, ctx->title, N_ELEMENTS(ctx->title));

    disp->lpVtbl->Release(disp);
    return true;
}

static void release_context(WinCtx *ctx)
{
    if (ctx->view)
        ctx->view->lpVtbl->Release(ctx->view);
    if (ctx->browser)
        ctx->browser->lpVtbl->Release(ctx->browser);
    memset(ctx, 0, sizeof(*ctx));
}

static void print_window(const WinCtx *ctx)
{
    wprintf(L"Explorer window  hwnd=%p  title: %ls\n",
            (void *) ctx->hwnd, ctx->title[0] ? ctx->title : L"(untitled)");
}

/* ---------------------------------------------------------- PIDL / CIDA help   */

/* Element `i` of a Shell IDList Array: aoffset[0] is the folder itself, the
 * items are relative to it. */
static PCIDLIST_ABSOLUTE cida_pidl(LPIDA cida, UINT i)
{
    return (PCIDLIST_ABSOLUTE)((const BYTE *)cida + cida->aoffset[i]);
}

/* The filesystem path of a PIDL: true and `out` filled for a real file, false
 * for a namespace item such as the search folder of a search-results view. */
static bool pidl_path(PCIDLIST_ABSOLUTE pidl, wchar_t *out, size_t cap)
{
    out[0] = 0;
    return pidl && SHGetPathFromIDListEx(pidl, out, (DWORD)cap, 0);
}

/* Do these two shell items point at the same file?
 * ILIsEqual alone is not enough: a search-results view is a virtual folder, so
 * its item PIDLs are relative to that search folder.  ILCombine turns them into
 * PIDLs that resolve to the real file, but they are not equal to the PIDL
 * SHParseDisplayName returns for that file - so compare the paths too. */
static bool pidls_match(PCIDLIST_ABSOLUTE a, PCIDLIST_ABSOLUTE b)
{
    if (!a || !b)
        return false;
    if (ILIsEqual(a, b))
        return true;

    wchar_t pa[MAX_PATH], pb[MAX_PATH];
    return pidl_path(a, pa, MAX_PATH) && pidl_path(b, pb, MAX_PATH) &&
           _wcsicmp(pa, pb) == 0;
}

/* Is this view item the file we are looking for? */
static bool item_is_target(PCIDLIST_ABSOLUTE folder, PCIDLIST_ABSOLUTE pidl,
                           PCIDLIST_ABSOLUTE target)
{
    PIDLIST_ABSOLUTE combined = ILCombine((PIDLIST_ABSOLUTE)folder,
                                         (PIDLIST_RELATIVE)pidl);
    bool eq = pidls_match(combined, target);
    if (combined)
        ILFree(combined);
    return eq;
}

/* Resolve a PIDL to a display name and, when it maps to the filesystem, a path.
 * `pidl` is relative to `folder`, except for the folder itself, which is
 * already absolute. */
static void describe_pidl(PCIDLIST_ABSOLUTE folder, PCIDLIST_ABSOLUTE pidl,
                          wchar_t *name, size_t nameCap,
                          wchar_t *path, size_t pathCap)
{
    name[0] = 0;
    path[0] = 0;

    PIDLIST_ABSOLUTE absolute = ILIsEqual(folder, pidl)
                                  ? (PIDLIST_ABSOLUTE)pidl
                                  : ILCombine((PIDLIST_ABSOLUTE)folder,
                                            (PIDLIST_RELATIVE)pidl);

    pidl_path(absolute, path, pathCap);        /* empty for namespace items */

    PWSTR disp = NULL;
    if (absolute && SUCCEEDED(SHGetNameFromIDList(absolute, SIGDN_NORMALDISPLAY, &disp))
        && disp) {
        wcsncpy_s(name, nameCap, disp, _TRUNCATE);
        CoTaskMemFree(disp);
    }

    if (absolute && absolute != pidl)
        ILFree(absolute);
}

static void free_cida(STGMEDIUM *medium, LPIDA cida)
{
    if (cida)
        GlobalUnlock(medium->hGlobal);
    ReleaseStgMedium(medium);
}

/* Read one Shell IDList Array from a view (SVGIO_SELECTION, SVGIO_ALLVIEW, ...).
 * On success *cida points into the locked HGLOBAL; the caller must free_cida it. */
static bool load_cida(IShellView *view, UINT flags, STGMEDIUM *medium, LPIDA *cida)
{
    ZeroMemory(medium, sizeof(*medium));   /* safe to release even on failure */
    *cida = NULL;

    IDataObject *data = NULL;
    if (FAILED(view->lpVtbl->GetItemObject(view, flags, &IID_IDataObject,
                                           (void **)&data)) || !data)
        return false;

    FORMATETC fmt;
    fmt.cfFormat = (CLIPFORMAT)RegisterClipboardFormatW(CFSTR_SHELLIDLIST); /* CF_IDLIST */
    fmt.ptd      = NULL;
    fmt.dwAspect = DVASPECT_CONTENT;
    fmt.lindex   = -1;
    fmt.tymed    = TYMED_HGLOBAL;

    HRESULT hr = data->lpVtbl->GetData(data, &fmt, medium);
    data->lpVtbl->Release(data);
    if (FAILED(hr))
        return false;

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
static bool cida_contains(LPIDA cida, SIZE_T bytes, PCIDLIST_ABSOLUTE target)
{
    PCIDLIST_ABSOLUTE folder = cida_pidl(cida, 0);

    for (UINT i = 1; i <= cida->cidl; ++i) {
        if (cida->aoffset[i] + 4 > bytes)      /* truncated array */
            break;
        if (item_is_target(folder, cida_pidl(cida, i), target))
            return true;
    }
    return false;
}

/* Does the view contain the file, looked up under `flags` (selection or all)? */
static bool view_contains(IShellView *view, UINT flags, PCIDLIST_ABSOLUTE target)
{
    STGMEDIUM medium;
    LPIDA cida;
    if (!load_cida(view, flags, &medium, &cida))
        return false;
    bool hit = cida_contains(cida, GlobalSize(medium.hGlobal), target);
    free_cida(&medium, cida);
    return hit;
}

/* Print every item of a view, in view order, highlighting the target file. */
static void print_view(IShellView *view, PCIDLIST_ABSOLUTE target)
{
    STGMEDIUM medium;
    LPIDA cida;
    if (!load_cida(view, VIEW_FLAGS(SVGIO_ALLVIEW), &medium, &cida)) {
        wprintf(L"  (the view exposes no item data object)\n");
        return;
    }

    SIZE_T bytes = GlobalSize(medium.hGlobal);
    PCIDLIST_ABSOLUTE folder = cida_pidl(cida, 0);

    wchar_t folderName[256], folderPath[1024];
    describe_pidl(folder, folder, folderName, N_ELEMENTS(folderName),
                  folderPath, N_ELEMENTS(folderPath));
    if (folderPath[0])
        wprintf(L"%ls\n", folderPath);
    else
        wprintf(L"%ls  (virtual view: a search-results folder, not a directory)\n",
                folderName[0] ? folderName : L"(unnamed view)");

    wprintf(L"  items (view order):\n");
    UINT shown = 0, matches = 0;

    for (UINT i = 1; i <= cida->cidl; ++i) {
        SIZE_T off = cida->aoffset[i];
        if (off + 4 > bytes) {
            wprintf(L"    (IDList array truncated - stopping)\n");
            break;
        }

        PCIDLIST_ABSOLUTE pidl = cida_pidl(cida, i);
        bool isTarget = target && item_is_target(folder, pidl, target);

        wchar_t name[512], path[MAX_PATH];
        describe_pidl(folder, pidl, name, N_ELEMENTS(name),
                      path, N_ELEMENTS(path));

        wprintf(L"  %ls%2u. %ls%ls%ls%ls%ls\n",
                isTarget ? L">> " : L"   ",
                i,
                name[0] ? name : L"(namespace item, no display name)",
                path[0] ? L"  [" : L"",
                path, /* The path is optional (namespace items have none). */
                path[0] ? L"]" : L"",
                isTarget ? L"   <== the file you asked for" : L"");
        ++shown;
        if (isTarget)
            ++matches;
    }

    if (shown == 0)
        wprintf(L"    (view is empty)\n");
    if (target && matches == 0)
        wprintf(L"  (the file you asked for is not in this view)\n");

    free_cida(&medium, cida);
}

/* -------------------------------------------------------------- window search */

/* Walk every Explorer window and test it with view_contains. If `onlyHwnd` is
 * set, only that window is considered. The FIRST match is left loaded in *out
 * so the caller can print it and release it afterwards; every other window's
 * context is released right away, so only one context is ever alive. */
static bool find_window(IShellWindows *windows, HWND onlyHwnd,
                        PCIDLIST_ABSOLUTE target, UINT flags, WinCtx *out)
{
    long total = 0;
    windows->lpVtbl->get_Count(windows, &total);

    for (long i = 0; i < total; ++i) {
        WinCtx ctx;
        if (!make_context(windows, i, &ctx))
            continue;

        if ((!onlyHwnd || ctx.hwnd == onlyHwnd) &&
            view_contains(ctx.view, flags, target)) {
            *out = ctx;
            return true;
        }
        release_context(&ctx);
    }
    return false;
}

/* Turn a command-line argument into an absolute PIDL.
 * Fallback: treat it as a plain filename, make it absolute against the current
 * directory, and try SHParseDisplayName once more. */
static PIDLIST_ABSOLUTE parse_argument(const wchar_t *arg)
{
    PIDLIST_ABSOLUTE pidl = NULL;

    if (SUCCEEDED(SHParseDisplayName(arg, NULL, &pidl, 0, NULL)) && pidl)
        return pidl;

    wchar_t full[MAX_PATH];
    if (GetFullPathNameW(arg, MAX_PATH, full, NULL) &&
        SUCCEEDED(SHParseDisplayName(full, NULL, &pidl, 0, NULL)) && pidl)
        return pidl;

    return NULL;
}

/* ------------------------------------------------------------------ main   */

int main(void)
{
    SetConsoleOutputCP(CP_UTF8);

    /* Get the arguments as wide strings (argv is ANSI even with /DUNICODE). */
    int    argc = 0;
    LPWSTR *argv = CommandLineToArgvW(GetCommandLineW(), &argc);
    if (!argv) {
        wprintf(L"CommandLineToArgvW failed\n");
        return 1;
    }

    /* IShellWindows works best on an STA thread. */
    if (FAILED(CoInitializeEx(NULL, COINIT_APARTMENTTHREADED))) {
        wprintf(L"CoInitializeEx failed\n");
        LocalFree(argv);
        return 1;
    }

    IShellWindows *windows = NULL;
    if (FAILED(CoCreateInstance(&CLSID_ShellWindows, NULL, CLSCTX_ALL,
                               &IID_IShellWindows, (void **)&windows)) || !windows) {
        wprintf(L"Could not create IShellWindows\n");
        LocalFree(argv);
        CoUninitialize();
        return 1;
    }

    int failures = 0;

    if (argc < 2) {
        /* Nothing to look for: list every Explorer window and its items. */
        long total = 0;
        windows->lpVtbl->get_Count(windows, &total);

        for (long i = 0; i < total; ++i) {
            WinCtx ctx;
            if (!make_context(windows, i, &ctx))
                continue;

            wprintf(L"--------------------------------------------------------------\n");
            print_window(&ctx);
            print_view(ctx.view, NULL);
            release_context(&ctx);
        }
    } else {
        /* The search ladder: foreground selection, then any selection, then
         * any view's contents. */
        const struct {
            UINT         flags;
            HWND         onlyHwnd;   /* NULL = any Explorer window */
            const wchar_t *how;      /* printed when this step succeeds */
        } ladder[] = {
            { VIEW_FLAGS(SVGIO_SELECTION), GetForegroundWindow(),
              L"selection of the foreground window" },
            { VIEW_FLAGS(SVGIO_SELECTION), NULL,
              L"selection of an Explorer window" },
            { VIEW_FLAGS(SVGIO_ALLVIEW),   NULL,
              L"contents of an Explorer window's view" },
        };

        for (int a = 1; a < argc; ++a) {
            wprintf(L"==============================================================\n");
            wprintf(L"looking for: %ls\n", argv[a]);

            PIDLIST_ABSOLUTE target = parse_argument(argv[a]);
            if (!target) {
                wprintf(L"ERROR: could not parse \"%ls\" into a shell item "
                        L"(SHParseDisplayName failed, even after making it "
                        L"absolute).\n", argv[a]);
                ++failures;
                continue;
            }

            WinCtx ctx;
            memset(&ctx, 0, sizeof(ctx));
            const wchar_t *how = NULL;

            for (size_t s = 0; s < N_ELEMENTS(ladder) && !how; ++s)
                if (find_window(windows, ladder[s].onlyHwnd, target,
                                ladder[s].flags, &ctx))
                    how = ladder[s].how;

            if (how) {
                wprintf(L"found via: %ls\n", how);
                print_window(&ctx);
                print_view(ctx.view, target);
            } else {
                wprintf(L"ERROR: no Explorer window shows \"%ls\" "
                        L"(its selection and its view do not contain it).\n",
                        argv[a]);
                ++failures;
            }

            release_context(&ctx);
            ILFree(target);
        }
    }

    windows->lpVtbl->Release(windows);
    LocalFree(argv);
    CoUninitialize();

    return failures ? 1 : 0;
}
