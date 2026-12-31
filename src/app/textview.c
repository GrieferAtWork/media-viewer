#include "definc.h"
#include "application_windows.h"

#include "textview.h"

#include <windows.h>
#include <string.h>

#include "../external/scintilla/include/Scintilla.h"

#include "window.h"
#include "input.h"
#include "config.h"
#include "util.h"

/* --------------------------------------------------------------------------
 * A text pane is one Scintilla child window plus a caller-supplied TextView. All
 * Scintilla access goes through the object's direct function, so nothing travels
 * through the message queue. Appearance comes from the app's Config; the number margin
 * follows the widest line number. doc/textview.md.
 * -------------------------------------------------------------------------- */

/* The only shared state: how many panes are alive. Scintilla's window classes
 * are registered with the first pane and released with the last one. */
static SRWLOCK g_pane_lock = SRWLOCK_INIT;
static int     g_pane_count = 0;

/* ------------------------------------------------------- class registration -- */

static bool pane_count_up(void)
{
    bool ok;

    AcquireSRWLockExclusive(&g_pane_lock);
    if (g_pane_count == 0) {
        ok = Scintilla_RegisterClasses(GetModuleHandleW(NULL)) != 0;
        if (!ok) util_set_error("Scintilla could not register its window classes");
    } else {
        ok = true;
    }
    if (ok) ++g_pane_count;
    ReleaseSRWLockExclusive(&g_pane_lock);

    return ok;
}

static void pane_count_down(void)
{
    AcquireSRWLockExclusive(&g_pane_lock);
    if (g_pane_count > 0 && --g_pane_count == 0) Scintilla_ReleaseResources();
    ReleaseSRWLockExclusive(&g_pane_lock);
}

/* ------------------------------------------------------- the document ------- */

static sptr_t sci(const TextView* tv, unsigned int msg, uptr_t w, sptr_t l)
{
    app_assert(tv != NULL);
    if (!tv->_fn) return 0;
    return tv->_fn(tv->_ptr, msg, w, l);
}

#define SC_RGB(r, g, b)     ((r) | ((g) << 8) | ((b) << 16))
#define SC_RGBA(r, g, b, a) ((r) | ((g) << 8) | ((b) << 16) | ((a) << 24))

static void apply_style(const TextView* tv)
{
    const Config* c = window_config(tv->_owner_window);

    int bg = SC_RGB(color_bgr_getr(c->display_bg), color_bgr_getg(c->display_bg),
                    color_bgr_getb(c->display_bg));
    int fg = SC_RGB(color_bgr_getr(c->text_fg),    color_bgr_getg(c->text_fg),
                    color_bgr_getb(c->text_fg));

    sci(tv, SCI_SETCODEPAGE, SC_CP_UTF8, 0);
    sci(tv, SCI_SETREADONLY, 0, 0);
    sci(tv, SCI_SETEOLMODE, SC_EOL_LF, 0);
    sci(tv, SCI_SETTABWIDTH, c->tab_width, 0);
    sci(tv, SCI_SETWRAPMODE, SC_WRAP_WORD, 0);

    /* Configure regular text (style 0) */
    const char* font = (c->font_name && c->font_name[0]) ? c->font_name : "Consolas";
    sci(tv, SCI_STYLESETFONT, STYLE_DEFAULT, (sptr_t)(intptr_t) font);
    sci(tv, SCI_STYLESETSIZEFRACTIONAL, STYLE_DEFAULT, c->font_size * 100); /* Scintilla already does DPI scaling for font sizes */
    sci(tv, SCI_STYLESETFORE, STYLE_DEFAULT, fg);
    sci(tv, SCI_STYLESETBACK, STYLE_DEFAULT, bg); // Background colour
    sci(tv, SCI_STYLECLEARALL, 0, 0); // Copy "STYLE_DEFAULT" into everything else

    /* Selection colour */
    sci(tv, SCI_SETSELBACK, 1, SC_RGB(color_bgr_getr(c->text_selection),
                                     color_bgr_getg(c->text_selection),
                                     color_bgr_getb(c->text_selection)));

    /* Current line highlight, solid caret */
    sci(tv, SCI_SETCARETLINEVISIBLE, 1, 0);
    sci(tv, SCI_SETCARETSTYLE, CARETSTYLE_LINE, 0);
    sci(tv, SCI_SETELEMENTCOLOUR, SC_ELEMENT_CARET_LINE_BACK,
        SC_RGB(color_bgr_getr(c->text_line_bg), color_bgr_getg(c->text_line_bg),
               color_bgr_getb(c->text_line_bg)));
    sci(tv, SCI_SETELEMENTCOLOUR, SC_ELEMENT_CARET,
        fg | (int)((unsigned)c->caret_alpha << 24));
    sci(tv, SCI_SETCARETPERIOD, c->caret_blink_ms, 0);
    sci(tv, SCI_SETCARETWIDTH, c->caret_width, 0);

    /* No padding margins. NOTE: Despite name, this has nothing to do with `SCI_SETMARGINS` */
    sci(tv, SCI_SETMARGINLEFT, 0, 0);
    sci(tv, SCI_SETMARGINRIGHT, 0, 0);

    /* Line-number margin on the left */
    sci(tv, SCI_SETMARGINS, 2, 0); /* 2 margins: lno-column, pad-column */
    sci(tv, SCI_SETMARGINTYPEN, 0, SC_MARGIN_NUMBER);
    sci(tv, SCI_STYLESETFORE, STYLE_LINENUMBER, SC_RGB(color_bgr_getr(c->text_number_fg),
                                                       color_bgr_getg(c->text_number_fg),
                                                       color_bgr_getb(c->text_number_fg)));
    sci(tv, SCI_STYLESETBACK, STYLE_LINENUMBER, SC_RGB(color_bgr_getr(c->text_number_bg),
                                                       color_bgr_getg(c->text_number_bg),
                                                       color_bgr_getb(c->text_number_bg)));
    sci(tv, SCI_SETMARGINWIDTHN, 1, c->number_pad); /* Width of pad-column */

    /* Make whitespace visible */
    sci(tv, SCI_SETELEMENTCOLOUR, SC_ELEMENT_WHITE_SPACE,
        SC_RGBA(color_bgr_getr(c->text_ws_fg), color_bgr_getg(c->text_ws_fg),
                color_bgr_getb(c->text_ws_fg), 0xff));
    sci(tv, SCI_SETVIEWWS, SCWS_VISIBLEALWAYS, 0);
    sci(tv, SCI_SETTABDRAWMODE, SCTD_LONGARROW, 0);
    sci(tv, SCI_SETWHITESPACESIZE, c->whitespace_size, 0);
}

static void set_number_margin(const TextView* tv)
{
    int lines = (int)sci(tv, SCI_GETLINECOUNT, 0, 0);
    char* buf = heap_format("%d", lines);
    int width = buf ? (int)sci(tv, SCI_TEXTWIDTH, STYLE_LINENUMBER, (sptr_t)(intptr_t)buf) : 16;
    free(buf);
    width += window_config(tv->_owner_window)->number_pad; /* Extra left-padding to match the pad column */
    sci(tv, SCI_SETMARGINWIDTHN, 0, width);
}

/* ------------------------ the pane's own window procedure ------------------ */

/* A pointer on the pane sends its mouse messages to the pane. The extra buttons
 * are the application's gestures: they are taken here, with the position
 * converted to main-window client coordinates, which is what the binding rules
 * read. */
static LRESULT pane_window_proc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp)
{
    TextView* tv = (TextView*)(intptr_t)app_GetWindowLongPtrW(mainthread_try_getapp(), hwnd, GWLP_USERDATA);

    switch (msg) {
        case WM_XBUTTONDOWN:
        case WM_XBUTTONDBLCLK: {
            POINT p = { (int)(short)LOWORD(lp), (int)(short)HIWORD(lp) };
            HWND parent = tv ? window_handle(tv->_owner_window) : NULL;
            if (parent) {
                gle_warnif(!app_ClientToScreen(mainthread_try_getapp(), hwnd, &p));
                app_ScreenToClient(mainthread_try_getapp(), parent, &p);
            }
            input_handle_x_button(tv->_owner_window, p.x, p.y, (int)HIWORD(wp));
            return 0;
        }
        case WM_XBUTTONUP:
            return 0;
    }

    return app_CallWindowProcW(mainthread_try_getapp(), tv ? tv->_base_proc : DefWindowProcW, hwnd, msg, wp, lp);
}

/* Open the pane window. Scintilla's classes are registered for as long as the
 * pane object lives, so only the window is created here. */
static bool pane_open(TextView* tv)
{
    if (tv->_hwnd && app_IsWindow(window_app(tv->_owner_window), tv->_hwnd)) return true;

    tv->_hwnd = app_CreateWindowExW(window_app(tv->_owner_window), 0, L"Scintilla", L"",
                                    WS_CHILD | WS_CLIPSIBLINGS, 0, 0, 1, 1,
                                    window_handle(tv->_owner_window),
                                    NULL, NULL, NULL);
    if (!tv->_hwnd) {
        util_set_error("could not create the text pane");
        return false;
    }

    tv->_base_proc = (WNDPROC)(intptr_t)app_GetWindowLongPtrW(window_app(tv->_owner_window), tv->_hwnd, GWLP_WNDPROC);
    (void)app_SetWindowLongPtrW(window_app(tv->_owner_window), tv->_hwnd, GWLP_USERDATA, (LONG_PTR)(intptr_t)tv);
    (void)app_SetWindowLongPtrW(window_app(tv->_owner_window), tv->_hwnd, GWLP_WNDPROC, (LONG_PTR)(intptr_t)pane_window_proc);

    tv->_fn  = (SciFnDirect)(intptr_t)app_SendMessageW(window_app(tv->_owner_window), tv->_hwnd, SCI_GETDIRECTFUNCTION, 0, 0);
    tv->_ptr = (sptr_t)(intptr_t)app_SendMessageW(window_app(tv->_owner_window), tv->_hwnd, SCI_GETDIRECTPOINTER, 0, 0);
    if (!tv->_fn || !tv->_ptr) {
        util_set_error("the text pane did not answer its direct function");
        gle_warnif(!app_DestroyWindow(window_app(tv->_owner_window), tv->_hwnd));
        tv->_hwnd = NULL;
        DBG_memset(&tv->_base_proc, sizeof tv->_base_proc);
        DBG_memset(&tv->_fn,        sizeof tv->_fn);
        DBG_memset(&tv->_ptr,       sizeof tv->_ptr);
        DBG_memset(&tv->_has_text,  sizeof tv->_has_text);
        DBG_memset(&tv->_visible,   sizeof tv->_visible);
        return false;
    }

    tv->_has_text = false;
    tv->_visible  = false;
    return true;
}

bool textview_init(TextView* tv, Window* owner_window)
{
    app_assert(tv != NULL);
    app_assert(owner_window != NULL);
    app_assert(window_handle(owner_window) != NULL);

    memset(tv, 0, sizeof *tv);
    if (!pane_count_up()) return false;

    tv->_owner_window = owner_window;
    if (!pane_open(tv)) {
        memset(tv, 0, sizeof *tv);
        pane_count_down();
        return false;
    }

    return true;
}

void textview_fini(TextView* tv)
{
    app_assert(tv != NULL);
    if (tv->_hwnd) {            /* storage whose pane never opened is not a pane */
        textview_hide(tv);
        pane_count_down();
    }
    DBG_memset(tv, sizeof(TextView));
}

bool textview_set_text(TextView* tv, const TextDoc* doc)
{
    app_assert(tv != NULL);
    app_assert(doc != NULL);
    if (!pane_open(tv)) return false;

    apply_style(tv);

    /* ADDTEXT takes a byte count, so NUL bytes inside the document survive;
     * the document is locked while the user reads it, so unlock it for the
     * insert and lock it again afterwards. */
    size_t len = doc ? doc->len : 0;

    sci(tv, SCI_SETREADONLY, 0, 0);
    sci(tv, SCI_CLEARALL, 0, 0);
    if (len > 0) sci(tv, SCI_ADDTEXT, (uptr_t)len, (sptr_t)(intptr_t) doc->data);
    sci(tv, SCI_SETREADONLY, 1, 0);

    if ((size_t)sci(tv, SCI_GETLENGTH, 0, 0) != len) {
        util_set_error("the text pane could not hold the document");
        return false;
    }

    sci(tv, SCI_SETSAVEPOINT, 0, 0);
    set_number_margin(tv);

    tv->_has_text = true;
    return true;
}

bool textview_has_document(const TextView* tv)
{
    app_assert(tv != NULL);
    return tv->_hwnd && app_IsWindow(window_app(tv->_owner_window), tv->_hwnd) && tv->_has_text;
}

void textview_layout(TextView* tv, int x, int y, int w, int h)
{
    app_assert(tv != NULL);
    Application* app = window_app(tv->_owner_window);
    if (w < 1) w = 1;
    if (h < 1) h = 1;

    /* Size and visibility in one operation: the place in the z order is the
     * caller's business. */
    gle_warnif(!app_SetWindowPos(app, tv->_hwnd, NULL, x, y, w, h,
                                 SWP_NOZORDER | SWP_NOACTIVATE |
                                 (tv->_visible ? 0 : SWP_SHOWWINDOW)));
    tv->_visible = true;
}

/* Put the pane's window at the bottom of the parent's children: everything the
 * window already shows stands above it. `above` is a window that has to end up
 * below the pane - the media pane's swap-chain window covers the area a preview
 * stands on - so it is moved under it. A pane already standing directly above
 * `above` is left alone: ordering it again passes it behind the media pane's
 * window and back, which shows as flicker. */
void textview_send_to_back(TextView* tv, HWND above)
{
    app_assert(tv != NULL);
    Application* app = window_app(tv->_owner_window);
    if (!tv->_hwnd || !app_IsWindow(app, tv->_hwnd)) return;
    if (app_GetWindow(app, tv->_hwnd, GW_HWNDNEXT) == above) return;

    gle_warnif(!app_SetWindowPos(app, tv->_hwnd, HWND_BOTTOM, 0, 0, 0, 0,
                                 SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE));
    if (above)
        gle_warnif(!app_SetWindowPos(app, above, tv->_hwnd, 0, 0, 0, 0,
                                     SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE));
}

/* Take the pane off the screen without giving up its document. */
void textview_unplace(TextView* tv)
{
    app_assert(tv != NULL);
    if (!tv->_hwnd || !app_IsWindow(window_app(tv->_owner_window), tv->_hwnd)) return;
    if (app_GetFocus(window_app(tv->_owner_window)) == tv->_hwnd) gle_warnif(!app_SetFocus(window_app(tv->_owner_window), window_handle(tv->_owner_window)));

    gle_warnif(!app_ShowWindow(window_app(tv->_owner_window), tv->_hwnd, SW_HIDE));
    tv->_visible = false;
}

void textview_hide(TextView* tv)
{
    app_assert(tv != NULL);
    if (!tv->_hwnd || !app_IsWindow(window_app(tv->_owner_window), tv->_hwnd)) return;
    if (app_GetFocus(window_app(tv->_owner_window)) == tv->_hwnd) gle_warnif(!app_SetFocus(window_app(tv->_owner_window), window_handle(tv->_owner_window)));

    /* The pane belongs to the item that filled it. Destroying it releases the
     * editor object, its document and its render surface; a later document
     * opens the window again. */
    gle_warnif(!app_DestroyWindow(window_app(tv->_owner_window), tv->_hwnd));
    tv->_hwnd = NULL;
    DBG_memset(&tv->_base_proc, sizeof tv->_base_proc);
    DBG_memset(&tv->_fn,        sizeof tv->_fn);
    DBG_memset(&tv->_ptr,       sizeof tv->_ptr);
    DBG_memset(&tv->_has_text,  sizeof tv->_has_text);
    DBG_memset(&tv->_visible,   sizeof tv->_visible);
}

/* The parent window owns the keyboard again: the pane keeps no focus. */
void textview_clear_focus(TextView* tv)
{
    app_assert(tv != NULL);
    if (tv->_hwnd && app_IsWindow(window_app(tv->_owner_window), tv->_hwnd) && window_handle(tv->_owner_window) && app_GetFocus(window_app(tv->_owner_window)) == tv->_hwnd)
        gle_warnif(!app_SetFocus(window_app(tv->_owner_window), window_handle(tv->_owner_window)));
}

bool textview_is_focused(const TextView* tv)
{
    app_assert(tv != NULL);
    return tv->_hwnd && app_IsWindow(window_app(tv->_owner_window), tv->_hwnd) && app_GetFocus(window_app(tv->_owner_window)) == tv->_hwnd;
}

bool textview_selection_range(const TextView* tv, int* lno1, int* col1,
                              int* lno2, int* col2)
{
    app_assert(tv != NULL);
    app_assert(lno1 != NULL); app_assert(col1 != NULL);
    app_assert(lno2 != NULL); app_assert(col2 != NULL);

    if (!tv->_has_text) return false;

    sptr_t a = sci(tv, SCI_GETSELECTIONSTART, 0, 0);
    sptr_t b = sci(tv, SCI_GETSELECTIONEND, 0, 0);
    if (a == b) return false;
    if (a > b) { sptr_t t = a; a = b; b = t; }

    *lno1 = (int)sci(tv, SCI_LINEFROMPOSITION, (uptr_t)a, 0) + 1;
    *col1 = (int)sci(tv, SCI_GETCOLUMN, (uptr_t)a, 0) + 1;
    *lno2 = (int)sci(tv, SCI_LINEFROMPOSITION, (uptr_t)b, 0) + 1;
    *col2 = (int)sci(tv, SCI_GETCOLUMN, (uptr_t)b, 0) + 1;
    return true;
}

/* Scintilla draws the caret only while the pane has focus. */
int textview_caret_line(const TextView* tv)
{
    app_assert(tv != NULL);
    if (!tv->_visible || !tv->_has_text || !textview_is_focused(tv)) return 0;
    return (int)sci(tv, SCI_LINEFROMPOSITION, (uptr_t)sci(tv, SCI_GETSELECTIONSTART, 0, 0), 0) + 1;
}

#ifndef WITHOUT_TESTS
HWND test_textview_handle(const TextView* tv)
{
    app_assert(tv != NULL);
    return tv->_hwnd;
}
#endif // !WITHOUT_TESTS

int textview_top_line(const TextView* tv)
{
    app_assert(tv != NULL);
    if (!tv->_has_text) return 0;
    return (int)sci(tv, SCI_GETFIRSTVISIBLELINE, 0, 0);
}

void textview_set_top_line(TextView* tv, int line)
{
    app_assert(tv != NULL);
    if (!tv->_has_text) return;

    int lines = (int)sci(tv, SCI_GETLINECOUNT, 0, 0);
    if (lines <= 0) return;

    if (line < 0) line = 0;
    if (line >= lines) line = lines - 1;

    /* The caret goes to the start of the line so the line highlight lands on
     * what the pane shows. */
    sptr_t caret = sci(tv, SCI_POSITIONFROMLINE, (uptr_t)line, 0);
    sci(tv, SCI_SETSEL, (uptr_t)caret, (sptr_t)(intptr_t)caret);
    sci(tv, SCI_SETFIRSTVISIBLELINE, (uptr_t)line, 0);
}

/* Scintilla keeps its own picture of the system (mouse, colours, resolution) and
 * its docs ask the top-level window to forward these messages to it. A pane with
 * no window is not forwarded to. */
void textview_forward_message(TextView* tv, UINT msg, WPARAM wp, LPARAM lp)
{
    app_assert(tv != NULL);
    if (tv->_hwnd && app_IsWindow(window_app(tv->_owner_window), tv->_hwnd)) app_SendMessageW(window_app(tv->_owner_window), tv->_hwnd, msg, wp, lp);
}

/* -------------------------- input the pane does not consume ---------------- */

/* Scintilla posts WM_NOTIFY only for keys it did not handle: ch is the key code,
 * modifiers the Scintilla modifier bits. The other notifications need margins,
 * hotspots, indicators, call tips or completion lists - this pane has none. */
bool textview_handle_notify(const TextView* tv, LPARAM lp)
{
    app_assert(tv != NULL);
    const SCNotification* n = (const SCNotification*)lp;
    if (!n || (HWND)(intptr_t)n->nmhdr.hwndFrom != tv->_hwnd) return false;

    switch (n->nmhdr.code) {
        case SCN_KEY:
            input_handle_key(tv->_owner_window, n->ch);
            return true;
        default:
            return false;
    }
}

#ifndef WITHOUT_TESTS
int test_textview_instance_count(void)   // [lock]
{
    AcquireSRWLockExclusive(&g_pane_lock);
    int n = g_pane_count;
    ReleaseSRWLockExclusive(&g_pane_lock);
    return n;
}

bool test_textview_is_showing(const TextView* tv)
{
    app_assert(tv != NULL);
    return tv->_hwnd && app_IsWindow(window_app(tv->_owner_window), tv->_hwnd) && tv->_has_text && tv->_visible;
}

/* -------------------------------------------------- self-test observables ---- */

int test_textview_line_count(const TextView* tv)    { return (int)sci(tv, SCI_GETLINECOUNT, 0, 0); }
int test_textview_number_margin(const TextView* tv) { return (int)sci(tv, SCI_GETMARGINWIDTHN, 0, 0); }

bool test_textview_wraps_words(const TextView* tv)  { return sci(tv, SCI_GETWRAPMODE, 0, 0) == SC_WRAP_WORD; }

/* Rows the document occupies: a wrapped line counts once per display row. */
int test_textview_display_lines(const TextView* tv)
{
    int lines = (int)sci(tv, SCI_GETLINECOUNT, 0, 0);
    int rows  = 0;
    for (int i = 0; i < lines; ++i) rows += (int)sci(tv, SCI_WRAPCOUNT, (uptr_t)i, 0);
    return rows;
}

int  test_textview_first_visible_line(const TextView* tv) { return (int)sci(tv, SCI_GETFIRSTVISIBLELINE, 0, 0); }
void test_textview_scroll_to_line(TextView* tv, int line) { sci(tv, SCI_SETFIRSTVISIBLELINE, (uptr_t)line, 0); }

/* Wrapping is computed while the pane draws, so a paint lays the text out. */
void test_textview_paint(TextView* tv)
{
    if (tv && tv->_hwnd && app_IsWindow(window_app(tv->_owner_window), tv->_hwnd)) app_SendMessageW(window_app(tv->_owner_window), tv->_hwnd, WM_PAINT, 0, 0);
}

/* The pane's key map reads the physical modifier state, so an injected key is not
 * fully under the caller's control. These commands do the same thing without a
 * keyboard. */
void test_textview_send_command(TextView* tv, unsigned int command)
{
    sci(tv, command, 0, 0);
}

/* The caret at a document position with nothing selected, or the range
 * [from,to) selected - a position without a keyboard. */
void test_textview_set_caret(TextView* tv, int position)
{
    sci(tv, SCI_SETSEL, (uptr_t)position, (sptr_t)(intptr_t)position);
}

void test_textview_select(TextView* tv, int from, int to)
{
    sci(tv, SCI_SETSEL, (uptr_t)from, (sptr_t)(intptr_t)to);
}

int test_textview_caret_line(const TextView* tv)
{
    return (int)sci(tv, SCI_LINEFROMPOSITION, (uptr_t)sci(tv, SCI_GETSELECTIONSTART, 0, 0), 0);
}

int test_textview_caret_column(const TextView* tv)
{
    return (int)sci(tv, SCI_GETCOLUMN, (uptr_t)sci(tv, SCI_GETSELECTIONSTART, 0, 0), 0);
}

bool test_textview_line_highlight_on(const TextView* tv) { return sci(tv, SCI_GETCARETLINEVISIBLE, 0, 0) != 0; }
int  test_textview_highlight_colour(const TextView* tv)
{
    return (int)sci(tv, SCI_GETELEMENTCOLOUR, SC_ELEMENT_CARET_LINE_BACK, 0);
}
int  test_textview_document_colour(const TextView* tv) { return (int)sci(tv, SCI_STYLEGETBACK, STYLE_DEFAULT, 0); }

void test_textview_focus(TextView* tv)
{
    if (tv && tv->_hwnd && app_IsWindow(window_app(tv->_owner_window), tv->_hwnd)) gle_warnif(!app_SetFocus(window_app(tv->_owner_window), tv->_hwnd));
}

void test_textview_clear_focus(TextView* tv)
{
    textview_clear_focus(tv);
}

TextDoc test_textview_text(const TextView* tv)
{
    TextDoc doc;
    doc.data = NULL;
    doc.len  = 0;

    size_t len = (size_t)sci(tv, SCI_GETLENGTH, 0, 0);
    doc.data = malloc(len + 1);
    if (!doc.data) return doc;

    if (len > 0) sci(tv, SCI_GETTEXT, (uptr_t)len, (sptr_t)(intptr_t) doc.data);
    doc.data[len] = 0;
    doc.len = len;
    return doc;
}
#endif // !WITHOUT_TESTS
