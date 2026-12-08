#include "dialogs.h"

#include "stubs.h"
#include "util.h"

/* --------------------------------------------------------------------------
   dialogs.c - comdlg32's standard pickers, LoadLibraryed on first use so the
   dll is never touched by a session that opens no dialog.
   -------------------------------------------------------------------------- */

typedef BOOL (*ChooseColorW_fn)(CHOOSECOLORW*);
typedef BOOL (*ChooseFontW_fn)(CHOOSEFONTW*);
typedef BOOL (*CommDlgExtendedError_fn)(void);

static HMODULE g_comdlg32 = NULL;   /* [0..1] loaded once, never freed */

static HMODULE comdlg32_dll(void)
{
    if (!g_comdlg32) g_comdlg32 = LoadLibraryW(L"comdlg32.dll");
    return g_comdlg32;
}

#ifndef WITHOUT_TESTS
static int      g_color_count   = 0;
static HWND     g_color_owner   = NULL;
static COLORREF g_color_current = 0;
static COLORREF g_color_answer  = 0;
static bool     g_answer_set    = false;

static int      g_font_count    = 0;
static HWND     g_font_owner    = NULL;
static wchar_t  g_font_current[LF_FACESIZE] = L"";
static wchar_t  g_font_answer[LF_FACESIZE]  = L"";

/* A face name copied into a LOGFONT slot is clipped to it. */
static void store_face(wchar_t* dst, const char* face)
{
    dst[0] = 0;
    if (!face) return;
    wchar_t* wide = wide_from_utf8(face);
    if (wide) {
        for (int i = 0; i < LF_FACESIZE - 1 && wide[i]; ++i) dst[i] = wide[i];
        free(wide);
    }
}
#endif // !WITHOUT_TESTS

bool dialog_pick_color(HWND owner, COLORREF current, COLORREF* out)
{
    app_assert(out != NULL);

#ifndef WITHOUT_TESTS
    if (stubs_active()) {
        ++g_color_count;
        g_color_owner   = owner;
        g_color_current = current;
        if (g_answer_set) { *out = g_color_answer; return true; }
        return false;
    }
#endif // !WITHOUT_TESTS

    HMODULE dll = comdlg32_dll();
    if (!dll) {
        util_set_error("could not load comdlg32.dll: %s", win_error_text(GetLastError()));
        return false;
    }

    ChooseColorW_fn choose = (ChooseColorW_fn)GetProcAddress(dll, "ChooseColorW");
    if (!choose) {
        util_set_error("comdlg32.dll has no ChooseColorW");
        return false;
    }

    /* The dialog's sixteen custom colour slots survive between pickers. */
    static COLORREF custom[16];

    CHOOSECOLORW cc;
    memset(&cc, 0, sizeof(cc));
    cc.lStructSize  = sizeof(cc);
    cc.hwndOwner    = owner;
    cc.rgbResult    = current;
    cc.lpCustColors = custom;
    cc.Flags        = CC_RGBINIT | CC_FULLOPEN;

    if (!choose(&cc)) {
        CommDlgExtendedError_fn extended =
            (CommDlgExtendedError_fn)GetProcAddress(dll, "CommDlgExtendedError");
        DWORD err = extended ? extended() : 0;
        util_set_error(err ? "the color dialog failed with code %lu" : "the color dialog was cancelled");
        return false;
    }

    *out = cc.rgbResult;
    return true;
}

bool dialog_pick_font(HWND owner, const char* current_face, char** out_face)
{
    app_assert(out_face != NULL);

#ifndef WITHOUT_TESTS
    if (stubs_active()) {
        ++g_font_count;
        g_font_owner = owner;
        store_face(g_font_current, current_face);
        if (g_font_answer[0]) { *out_face = heap_dup_w(g_font_answer); return true; }
        return false;
    }
#endif // !WITHOUT_TESTS

    HMODULE dll = comdlg32_dll();
    if (!dll) {
        util_set_error("could not load comdlg32.dll: %s", win_error_text(GetLastError()));
        return false;
    }

    ChooseFontW_fn choose = (ChooseFontW_fn)GetProcAddress(dll, "ChooseFontW");
    if (!choose) {
        util_set_error("comdlg32.dll has no ChooseFontW");
        return false;
    }

    LOGFONTW lf;
    memset(&lf, 0, sizeof(lf));
    if (current_face) {
        wchar_t* face = wide_from_utf8(current_face);
        if (face) {
            /* A face name longer than the LOGFONT slot is clipped to it. */
            for (int i = 0; i < LF_FACESIZE - 1 && face[i]; ++i) lf.lfFaceName[i] = face[i];
            free(face);
        }
    }

    CHOOSEFONTW cf;
    memset(&cf, 0, sizeof(cf));
    cf.lStructSize = sizeof(cf);
    cf.hwndOwner   = owner;
    cf.lpLogFont   = &lf;
    cf.Flags       = CF_INITTOLOGFONTSTRUCT | CF_SCREENFONTS;

    if (!choose(&cf)) {
        CommDlgExtendedError_fn extended =
            (CommDlgExtendedError_fn)GetProcAddress(dll, "CommDlgExtendedError");
        DWORD err = extended ? extended() : 0;
        util_set_error(err ? "the font dialog failed with code %lu" : "the font dialog was cancelled");
        return false;
    }

    *out_face = heap_dup_w(lf.lfFaceName);
    return *out_face != NULL;
}

#ifndef WITHOUT_TESTS
int      test_dialog_color_count(void)   { return g_color_count; }
HWND     test_dialog_color_owner(void)   { return g_color_owner; }
COLORREF test_dialog_color_current(void) { return g_color_current; }
void     test_dialog_answer_color(COLORREF rgb)
{
    g_color_answer = rgb;
    g_answer_set   = true;
}

int      test_dialog_font_count(void)  { return g_font_count; }
HWND     test_dialog_font_owner(void)  { return g_font_owner; }
char*    test_dialog_font_current(void) { return heap_dup_w(g_font_current); }
void     test_dialog_answer_font(const char* face)
{
    /* An empty face means the recorded dialog was cancelled. */
    store_face(g_font_answer, face);
}
#endif // !WITHOUT_TESTS
