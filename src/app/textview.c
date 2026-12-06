#include "definc.h"
//

#include "textview.h"

#include <windows.h>
#include <string.h>

#include "../external/scintilla/include/Scintilla.h"

#include "window.h"
#include "input.h"
#include "config.h"
#include "util.h"

/* --------------------------------------------------------------------------
    The pane is one child window. Everything the application needs from
    Scintilla goes through its direct function, so no message has to travel
    through the window's message queue.

    | what is set                    | where it comes from                |
    |--------------------------------|------------------------------------|
    | font, size, text/pane colours  | config                             |
    | every other appearance value   | literals in apply_style()          |
    | number margin                  | measured from the widest line      |
    |                                | number                             |
    -------------------------------------------------------------------------- */

static HWND        g_edit      = NULL;
static WNDPROC     g_base_proc = NULL;
static SciFnDirect g_fn        = NULL;
static sptr_t      g_ptr       = 0;
static bool        g_classes   = false;
static bool        g_has_text  = false;
static bool        g_visible   = false;

static sptr_t sci(unsigned int msg, uptr_t w, sptr_t l)
{
    if (!g_fn) return 0;
    return g_fn(g_ptr, msg, w, l);
}

/* ------------------------------------------------------- the document ------- */

#define SC_RGB(r, g, b)     ((r) | ((g) << 8) | ((b) << 16))
#define SC_RGBA(r, g, b, a) ((r) | ((g) << 8) | ((b) << 16) | ((a) << 24))

static void apply_style(void)
{
    const Config* c = config();

    int bg = SC_RGB(c->display_bg[0], c->display_bg[1], c->display_bg[2]);
    int fg = SC_RGB(c->text_fg[0],    c->text_fg[1],    c->text_fg[2]);

    sci(SCI_SETCODEPAGE, SC_CP_UTF8, 0);
    sci(SCI_SETREADONLY, 0, 0);
    sci(SCI_SETEOLMODE, SC_EOL_LF, 0);
    sci(SCI_SETTABWIDTH, 4, 0);
    sci(SCI_SETWRAPMODE, SC_WRAP_WORD, 0);

    /* Configure regular text (style 0) */
    const char* font = (c->font_name && c->font_name[0]) ? c->font_name : "Consolas";
    sci(SCI_STYLESETFONT, STYLE_DEFAULT, (sptr_t)(intptr_t) font);
    sci(SCI_STYLESETSIZEFRACTIONAL, STYLE_DEFAULT, c->font_size * 100); /* Scintilla already does DPI scaling for font sizes */
    sci(SCI_STYLESETFORE, STYLE_DEFAULT, fg);
    sci(SCI_STYLESETBACK, STYLE_DEFAULT, bg); // Background colour
    sci(SCI_STYLECLEARALL, 0, 0); // Copy "STYLE_DEFAULT" into everything else

    /* Selection colour */
    sci(SCI_SETSELBACK, 1, SC_RGB(102, 153, 204));

    /* Current line highlight, solid caret */
    sci(SCI_SETCARETLINEVISIBLE, 1, 0);
    sci(SCI_SETCARETSTYLE, CARETSTYLE_LINE, 0);
    sci(SCI_SETELEMENTCOLOUR, SC_ELEMENT_CARET_LINE_BACK, SC_RGB(51, 51, 51));
    sci(SCI_SETELEMENTCOLOUR, SC_ELEMENT_CARET, fg | (200 << 24));
    sci(SCI_SETCARETPERIOD, 500, 0);
    sci(SCI_SETCARETWIDTH, 1, 0);

    /* No padding margins. NOTE: Despite name, this has nothing to do with `SCI_SETMARGINS` */
    sci(SCI_SETMARGINLEFT, 0, 0);
    sci(SCI_SETMARGINRIGHT, 0, 0);

    /* Line-number margin on the left */
    sci(SCI_SETMARGINS, 2, 0); /* 2 margins: lno-column, pad-column */
    sci(SCI_SETMARGINTYPEN, 0, SC_MARGIN_NUMBER);
    sci(SCI_STYLESETFORE, STYLE_LINENUMBER, SC_RGB(192, 192, 192));
    sci(SCI_STYLESETBACK, STYLE_LINENUMBER, SC_RGB(51, 51, 51));
    sci(SCI_SETMARGINWIDTHN, 1, 10); /* Width of pad-column */

    /* Make whitespace visible */
    sci(SCI_SETELEMENTCOLOUR, SC_ELEMENT_WHITE_SPACE, SC_RGB(255, 128, 128));
    sci(SCI_SETVIEWWS, SCWS_VISIBLEALWAYS, 0);
    sci(SCI_SETTABDRAWMODE, SCTD_LONGARROW, 0);
    sci(SCI_SETWHITESPACESIZE, 1, 0);
}

static void set_number_margin(void)
{
    int lines = (int)sci(SCI_GETLINECOUNT, 0, 0);
#if INT_MAX == 2147483647
    char buf[sizeof("2147483647")];
    sprintf(buf, "%d", lines);
    int width = (int)sci(SCI_TEXTWIDTH, STYLE_LINENUMBER, (sptr_t)(intptr_t)buf);
#else
    char *buf = heap_format("%d", lines);
    int width = buf ? (int)sci(SCI_TEXTWIDTH, STYLE_LINENUMBER, (sptr_t)(intptr_t)buf) : 16;
    free(buf);
#endif
    sci(SCI_SETMARGINWIDTHN, 0, width);
}

/* ------------------------ the pane's own window procedure ------------------ */

/* The pointer sitting on the pane sends its mouse messages to the pane, and
   Scintilla has no use for the extra buttons. They are the application's
   gestures, so they are taken here and run with the position converted into
   main-window client coordinates - the binding rules read the client area. */
static LRESULT pane_window_proc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp)
{
    switch (msg) {
        case WM_XBUTTONDOWN:
        case WM_XBUTTONDBLCLK: {
            POINT p = { (int)(short)LOWORD(lp), (int)(short)HIWORD(lp) };
            HWND main = window_handle();
            if (main) {
                ClientToScreen(hwnd, &p);
                ScreenToClient(main, &p);
            }
            input_handle_x_button(p.x, p.y, (int)HIWORD(wp));
            return 0;
        }
        case WM_XBUTTONUP:
            return 0;
    }
    return CallWindowProcW(g_base_proc, hwnd, msg, wp, lp);
}

static bool pane_create(void)
{
    HWND parent = window_handle();
    if (!parent) return false;
    if (g_edit && IsWindow(g_edit)) return true;

    if (!g_classes) {
        if (!Scintilla_RegisterClasses(GetModuleHandleW(NULL))) {
            util_set_error("Scintilla could not register its window classes");
            return false;
        }
        g_classes = true;
    }

    g_edit = CreateWindowExW(0, L"Scintilla", L"", WS_CHILD, 0, 0, 1, 1,
                             parent, NULL, NULL, NULL);
    if (!g_edit) {
        util_set_error("could not create the text pane");
        return false;
    }

    g_base_proc = (WNDPROC)(intptr_t)GetWindowLongPtrW(g_edit, GWLP_WNDPROC);
    SetWindowLongPtrW(g_edit, GWLP_WNDPROC, (LONG_PTR)(intptr_t)pane_window_proc);

    g_fn  = (SciFnDirect)(intptr_t)SendMessageW(g_edit, SCI_GETDIRECTFUNCTION, 0, 0);
    g_ptr = (sptr_t)(intptr_t)SendMessageW(g_edit, SCI_GETDIRECTPOINTER, 0, 0);
    if (!g_fn || !g_ptr) {
        util_set_error("the text pane did not answer its direct function");
        DestroyWindow(g_edit);
        g_edit = NULL;
        return false;
    }

    g_has_text = false;
    return true;
}

bool textview_set_text(const TextDoc* doc)
{
    if (!pane_create()) return false;

    apply_style();

    /* ADDTEXT takes a byte count, so NUL bytes inside the document survive;
       the document is locked while the user reads it, so unlock it for the
       insert and lock it again afterwards. */
    size_t len = doc ? doc->len : 0;

    sci(SCI_SETREADONLY, 0, 0);
    sci(SCI_CLEARALL, 0, 0);
    if (len > 0) sci(SCI_ADDTEXT, (uptr_t)len, (sptr_t)(intptr_t) doc->data);
    sci(SCI_SETREADONLY, 1, 0);

    if ((size_t)sci(SCI_GETLENGTH, 0, 0) != len) {
        util_set_error("the text pane could not hold the document");
        return false;
    }

    sci(SCI_SETSAVEPOINT, 0, 0);
    set_number_margin();

    g_has_text = true;
    return true;
}

bool textview_has_document(void)
{
    return g_edit && IsWindow(g_edit) && g_has_text;
}

void textview_layout(int x, int y, int w, int h)
{
    if (!g_edit || !IsWindow(g_edit) || !g_has_text) { textview_hide(); return; }
    if (w < 1) w = 1;
    if (h < 1) h = 1;

    if (!g_visible) { ShowWindow(g_edit, SW_SHOW); g_visible = true; }
    MoveWindow(g_edit, x, y, w, h, TRUE);
}

void textview_hide(void)
{
    if (!g_edit || !IsWindow(g_edit)) return;
    if (GetFocus() == g_edit) SetFocus(window_handle());

    /* The pane belongs to the item that filled it. Destroying it releases the
       editor object, its document and its render surface; the next text media
       creates one again. */
    DestroyWindow(g_edit);
    g_edit      = NULL;
    g_base_proc = NULL;
    g_fn        = NULL;
    g_ptr       = 0;
    g_has_text  = false;
    g_visible   = false;
}

/* The main window owns the keyboard again: the pane keeps no focus. */
void textview_clear_focus(void)
{
    HWND parent = window_handle();
    if (g_edit && IsWindow(g_edit) && parent && GetFocus() == g_edit) SetFocus(parent);
}

bool textview_is_showing(void)
{
    return g_edit && IsWindow(g_edit) && g_has_text && g_visible;
}

/* Scintilla keeps its own picture of the system (mouse settings, colour scheme,
   monitor resolution) and the documentation asks the top-level window to
   forward these messages to it. A pane that is not there is not forwarded to. */
void textview_forward_message(UINT msg, WPARAM wp, LPARAM lp)
{
    if (g_edit && IsWindow(g_edit)) SendMessageW(g_edit, msg, wp, lp);
}

bool textview_is_focused(void)
{
    return g_edit && IsWindow(g_edit) && GetFocus() == g_edit;
}

/* -------------------------- input the pane does not consume ---------------- */

/* Scintilla posts WM_NOTIFY for keys it did not handle: ch holds the key code,
   modifiers the Scintilla modifier bits. Every other notification reports input
   the pane acted on (SCN_CHARADDED, SCN_DOUBLECLICK, SCN_MODIFIED, SCN_ZOOM)
   or state it changed itself, and the click notifications that exist
   (SCN_MARGINCLICK, SCN_HOTSPOT*, SCN_INDICATOR*, SCN_CALLTIPCLICK, dwell,
   autocompletion, user lists) need sensitive margins, hotspots, indicators,
   call tips or completion lists - none of which this pane uses. */
bool textview_handle_notify(LPARAM lp)
{
    const SCNotification* n = (const SCNotification*)lp;
    if (!n || (HWND)(intptr_t)n->nmhdr.hwndFrom != g_edit) return false;

    switch (n->nmhdr.code) {
        case SCN_KEY:
            input_handle_key(n->ch);
            return true;
        default:
            return false;
    }
}

void textview_shutdown(void)
{
    textview_hide();

    if (g_classes) {
        Scintilla_ReleaseResources();
        g_classes = false;
    }
}

/* -------------------------------------------------- self-test observables ---- */

HWND test_textview_handle(void) { return g_edit; }

int test_textview_line_count(void)        { return (int)sci(SCI_GETLINECOUNT, 0, 0); }
int test_textview_number_margin(void)     { return (int)sci(SCI_GETMARGINWIDTHN, 0, 0); }

bool test_textview_wraps_words(void)      { return sci(SCI_GETWRAPMODE, 0, 0) == SC_WRAP_WORD; }

/* Rows the document occupies: a wrapped line counts once per display row. */
int test_textview_display_lines(void)
{
    int lines = (int)sci(SCI_GETLINECOUNT, 0, 0);
    int rows  = 0;
    for (int i = 0; i < lines; ++i) rows += (int)sci(SCI_WRAPCOUNT, (uptr_t)i, 0);
    return rows;
}

int  test_textview_first_visible_line(void) { return (int)sci(SCI_GETFIRSTVISIBLELINE, 0, 0); }
void test_textview_scroll_to_line(int line) { sci(SCI_SETFIRSTVISIBLELINE, (uptr_t)line, 0); }

/* Wrapping is computed while the pane draws, so a paint lays the text out. */
void test_textview_paint(void)
{
    if (g_edit && IsWindow(g_edit)) SendMessageW(g_edit, WM_PAINT, 0, 0);
}

void test_textview_send_key(unsigned int vk)
{
    if (!g_edit || !IsWindow(g_edit)) return;
    SendMessageW(g_edit, WM_KEYDOWN, vk, 0);
    SendMessageW(g_edit, WM_KEYUP,   vk, 0);
}

int test_textview_caret_line(void)
{
    return (int)sci(SCI_LINEFROMPOSITION, (uptr_t)sci(SCI_GETSELECTIONSTART, 0, 0), 0);
}

int test_textview_caret_column(void)
{
    return (int)sci(SCI_GETCOLUMN, (uptr_t)sci(SCI_GETSELECTIONSTART, 0, 0), 0);
}

bool test_textview_line_highlight_on(void) { return sci(SCI_GETCARETLINEVISIBLE, 0, 0) != 0; }
int  test_textview_highlight_colour(void)
{
    return (int)sci(SCI_GETELEMENTCOLOUR, SC_ELEMENT_CARET_LINE_BACK, 0);
}
int  test_textview_document_colour(void)   { return (int)sci(SCI_STYLEGETBACK, STYLE_DEFAULT, 0); }

void test_textview_focus(void)
{
    if (g_edit && IsWindow(g_edit)) SetFocus(g_edit);
}

void test_textview_clear_focus(void)
{
    textview_clear_focus();
}

TextDoc test_textview_text(void)
{
    TextDoc doc;
    doc.data = NULL;
    doc.len  = 0;

    size_t len = (size_t)sci(SCI_GETLENGTH, 0, 0);
    doc.data = heap_alloc(len + 1);
    if (!doc.data) return doc;

    if (len > 0) sci(SCI_GETTEXT, (uptr_t)len, (sptr_t)(intptr_t) doc.data);
    doc.data[len] = 0;
    doc.len = len;
    return doc;
}
