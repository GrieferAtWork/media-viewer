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
    A pane is one child window and one heap object. Everything the application
    needs from Scintilla goes through that object's direct function, so no
    message has to travel through the window's message queue.

    | what is set                    | where it comes from                |
    |--------------------------------|------------------------------------|
    | font, size, text/pane colours  | config                             |
    | every other appearance value   | literals in apply_style()          |
    | number margin                  | measured from the widest line      |
    |                                | number                             |
    -------------------------------------------------------------------------- */

/* The only shared state: how many panes are alive. Scintilla's window classes
   are registered with the first pane and released with the last one. */
static SRWLOCK g_pane_lock = SRWLOCK_INIT;
static int     g_pane_count = 0;

struct TextView {
    HWND        hwnd;      /* the pane window; NULL while the pane is hidden */
    HWND        parent;    /* the window the pane is a child of              */
    WNDPROC     base_proc; /* Scintilla's own window procedure               */
    SciFnDirect fn;        /* Scintilla's direct call for this pane         */
    sptr_t      ptr;       /* its pointer                                   */
    bool        has_text;  /* the pane holds a document                     */
    bool        visible;   /* the pane window is shown                      */
};

static sptr_t sci(const TextView* tv, unsigned int msg, uptr_t w, sptr_t l)
{
    if (!tv || !tv->fn) return 0;
    return tv->fn(tv->ptr, msg, w, l);
}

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

int textview_instance_count(void)
{
    AcquireSRWLockExclusive(&g_pane_lock);
    int n = g_pane_count;
    ReleaseSRWLockExclusive(&g_pane_lock);
    return n;
}

/* ------------------------------------------------------- the document ------- */

#define SC_RGB(r, g, b)     ((r) | ((g) << 8) | ((b) << 16))
#define SC_RGBA(r, g, b, a) ((r) | ((g) << 8) | ((b) << 16) | ((a) << 24))

static void apply_style(const TextView* tv)
{
    const Config* c = config();

    int bg = SC_RGB(c->display_bg[0], c->display_bg[1], c->display_bg[2]);
    int fg = SC_RGB(c->text_fg[0],    c->text_fg[1],    c->text_fg[2]);

    sci(tv, SCI_SETCODEPAGE, SC_CP_UTF8, 0);
    sci(tv, SCI_SETREADONLY, 0, 0);
    sci(tv, SCI_SETEOLMODE, SC_EOL_LF, 0);
    sci(tv, SCI_SETTABWIDTH, 4, 0);
    sci(tv, SCI_SETWRAPMODE, SC_WRAP_WORD, 0);

    /* Configure regular text (style 0) */
    const char* font = (c->font_name && c->font_name[0]) ? c->font_name : "Consolas";
    sci(tv, SCI_STYLESETFONT, STYLE_DEFAULT, (sptr_t)(intptr_t) font);
    sci(tv, SCI_STYLESETSIZEFRACTIONAL, STYLE_DEFAULT, c->font_size * 100); /* Scintilla already does DPI scaling for font sizes */
    sci(tv, SCI_STYLESETFORE, STYLE_DEFAULT, fg);
    sci(tv, SCI_STYLESETBACK, STYLE_DEFAULT, bg); // Background colour
    sci(tv, SCI_STYLECLEARALL, 0, 0); // Copy "STYLE_DEFAULT" into everything else

    /* Selection colour */
    sci(tv, SCI_SETSELBACK, 1, SC_RGB(102, 153, 204));

    /* Current line highlight, solid caret */
    sci(tv, SCI_SETCARETLINEVISIBLE, 1, 0);
    sci(tv, SCI_SETCARETSTYLE, CARETSTYLE_LINE, 0);
    sci(tv, SCI_SETELEMENTCOLOUR, SC_ELEMENT_CARET_LINE_BACK, SC_RGB(51, 51, 51));
    sci(tv, SCI_SETELEMENTCOLOUR, SC_ELEMENT_CARET, fg | (200 << 24));
    sci(tv, SCI_SETCARETPERIOD, 500, 0);
    sci(tv, SCI_SETCARETWIDTH, 1, 0);

    /* No padding margins. NOTE: Despite name, this has nothing to do with `SCI_SETMARGINS` */
    sci(tv, SCI_SETMARGINLEFT, 0, 0);
    sci(tv, SCI_SETMARGINRIGHT, 0, 0);

    /* Line-number margin on the left */
    sci(tv, SCI_SETMARGINS, 2, 0); /* 2 margins: lno-column, pad-column */
    sci(tv, SCI_SETMARGINTYPEN, 0, SC_MARGIN_NUMBER);
    sci(tv, SCI_STYLESETFORE, STYLE_LINENUMBER, SC_RGB(192, 192, 192));
    sci(tv, SCI_STYLESETBACK, STYLE_LINENUMBER, SC_RGB(51, 51, 51));
    sci(tv, SCI_SETMARGINWIDTHN, 1, 10); /* Width of pad-column */

    /* Make whitespace visible */
    sci(tv, SCI_SETELEMENTCOLOUR, SC_ELEMENT_WHITE_SPACE, SC_RGB(255, 128, 128));
    sci(tv, SCI_SETVIEWWS, SCWS_VISIBLEALWAYS, 0);
    sci(tv, SCI_SETTABDRAWMODE, SCTD_LONGARROW, 0);
    sci(tv, SCI_SETWHITESPACESIZE, 1, 0);
}

static void set_number_margin(const TextView* tv)
{
    int lines = (int)sci(tv, SCI_GETLINECOUNT, 0, 0);
    char* buf = heap_format("%d", lines);
    int width = buf ? (int)sci(tv, SCI_TEXTWIDTH, STYLE_LINENUMBER, (sptr_t)(intptr_t)buf) : 16;
    free(buf);
    width += 10; /* Extra left-padding to match second margin */
    sci(tv, SCI_SETMARGINWIDTHN, 0, width);
}

/* ------------------------ the pane's own window procedure ------------------ */

/* The pointer sitting on the pane sends its mouse messages to the pane, and
   Scintilla has no use for the extra buttons. They are the application's
   gestures, so they are taken here and run with the position converted into
   main-window client coordinates - the binding rules read the client area. */
static LRESULT pane_window_proc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp)
{
    TextView* tv = (TextView*)(intptr_t)GetWindowLongPtrW(hwnd, GWLP_USERDATA);

    switch (msg) {
        case WM_XBUTTONDOWN:
        case WM_XBUTTONDBLCLK: {
            POINT p = { (int)(short)LOWORD(lp), (int)(short)HIWORD(lp) };
            if (tv && tv->parent) {
                ClientToScreen(hwnd, &p);
                ScreenToClient(tv->parent, &p);
            }
            input_handle_x_button(p.x, p.y, (int)HIWORD(wp));
            return 0;
        }
        case WM_XBUTTONUP:
            return 0;
    }

    return CallWindowProcW(tv ? tv->base_proc : DefWindowProcW, hwnd, msg, wp, lp);
}

/* Open the pane window. Scintilla's classes are registered for as long as the
   pane object lives, so only the window is created here. */
static bool pane_open(TextView* tv)
{
    if (tv->hwnd && IsWindow(tv->hwnd)) return true;

    tv->hwnd = CreateWindowExW(0, L"Scintilla", L"", WS_CHILD, 0, 0, 1, 1,
                               tv->parent, NULL, NULL, NULL);
    if (!tv->hwnd) {
        util_set_error("could not create the text pane");
        return false;
    }

    tv->base_proc = (WNDPROC)(intptr_t)GetWindowLongPtrW(tv->hwnd, GWLP_WNDPROC);
    SetWindowLongPtrW(tv->hwnd, GWLP_USERDATA, (LONG_PTR)(intptr_t)tv);
    SetWindowLongPtrW(tv->hwnd, GWLP_WNDPROC, (LONG_PTR)(intptr_t)pane_window_proc);

    tv->fn  = (SciFnDirect)(intptr_t)SendMessageW(tv->hwnd, SCI_GETDIRECTFUNCTION, 0, 0);
    tv->ptr = (sptr_t)(intptr_t)SendMessageW(tv->hwnd, SCI_GETDIRECTPOINTER, 0, 0);
    if (!tv->fn || !tv->ptr) {
        util_set_error("the text pane did not answer its direct function");
        DestroyWindow(tv->hwnd);
        tv->hwnd = NULL;
        return false;
    }

    tv->has_text = false;
    tv->visible  = false;
    return true;
}

TextView* textview_create(HWND parent)
{
    if (!parent) {
        util_set_error("the text pane needs a parent window");
        return NULL;
    }
    if (!pane_count_up()) return NULL;

    TextView* tv = heap_alloc_zero(sizeof(TextView));
    if (!tv) {
        util_set_error("could not allocate the text pane");
        pane_count_down();
        return NULL;
    }

    tv->parent = parent;
    if (!pane_open(tv)) {
        free(tv);
        pane_count_down();
        return NULL;
    }

    return tv;
}

void textview_destroy(TextView* tv)
{
    if (!tv) return;
    textview_hide(tv);
    free(tv);
    pane_count_down();
}

bool textview_set_text(TextView* tv, const TextDoc* doc)
{
    if (!tv) return false;
    if (!pane_open(tv)) return false;

    apply_style(tv);

    /* ADDTEXT takes a byte count, so NUL bytes inside the document survive;
       the document is locked while the user reads it, so unlock it for the
       insert and lock it again afterwards. */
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

    tv->has_text = true;
    return true;
}

bool textview_has_document(const TextView* tv)
{
    return tv && tv->hwnd && IsWindow(tv->hwnd) && tv->has_text;
}

void textview_layout(TextView* tv, int x, int y, int w, int h)
{
    if (!tv) return;
    if (!tv->hwnd || !IsWindow(tv->hwnd) || !tv->has_text) { textview_hide(tv); return; }
    if (w < 1) w = 1;
    if (h < 1) h = 1;

    if (!tv->visible) { ShowWindow(tv->hwnd, SW_SHOW); tv->visible = true; }
    MoveWindow(tv->hwnd, x, y, w, h, TRUE);
}

void textview_hide(TextView* tv)
{
    if (!tv || !tv->hwnd || !IsWindow(tv->hwnd)) return;
    if (GetFocus() == tv->hwnd) SetFocus(tv->parent);

    /* The pane belongs to the item that filled it. Destroying it releases the
       editor object, its document and its render surface; a later document
       opens the window again. */
    DestroyWindow(tv->hwnd);
    tv->hwnd      = NULL;
    tv->base_proc = NULL;
    tv->fn        = NULL;
    tv->ptr       = 0;
    tv->has_text  = false;
    tv->visible   = false;
}

/* The parent window owns the keyboard again: the pane keeps no focus. */
void textview_clear_focus(TextView* tv)
{
    if (tv && tv->hwnd && IsWindow(tv->hwnd) && tv->parent && GetFocus() == tv->hwnd)
        SetFocus(tv->parent);
}

bool textview_is_showing(const TextView* tv)
{
    return tv && tv->hwnd && IsWindow(tv->hwnd) && tv->has_text && tv->visible;
}

bool textview_is_focused(const TextView* tv)
{
    return tv && tv->hwnd && IsWindow(tv->hwnd) && GetFocus() == tv->hwnd;
}

HWND textview_handle(const TextView* tv)
{
    return tv ? tv->hwnd : NULL;
}

/* Scintilla keeps its own picture of the system (mouse settings, colour scheme,
   monitor resolution) and the documentation asks the top-level window to
   forward these messages to it. A pane whose window is not there is not
   forwarded to. */
void textview_forward_message(TextView* tv, UINT msg, WPARAM wp, LPARAM lp)
{
    if (tv && tv->hwnd && IsWindow(tv->hwnd)) SendMessageW(tv->hwnd, msg, wp, lp);
}

/* -------------------------- input the pane does not consume ---------------- */

/* Scintilla posts WM_NOTIFY for keys it did not handle: ch holds the key code,
   modifiers the Scintilla modifier bits. Every other notification reports input
   the pane acted on (SCN_CHARADDED, SCN_DOUBLECLICK, SCN_MODIFIED, SCN_ZOOM)
   or state it changed itself, and the click notifications that exist
   (SCN_MARGINCLICK, SCN_HOTSPOT*, SCN_INDICATOR*, SCN_CALLTIPCLICK, dwell,
   autocompletion, user lists) need sensitive margins, hotspots, indicators,
   call tips or completion lists - none of which this pane uses. */
bool textview_handle_notify(const TextView* tv, LPARAM lp)
{
    const SCNotification* n = (const SCNotification*)lp;
    if (!n || (HWND)(intptr_t)n->nmhdr.hwndFrom != (tv ? tv->hwnd : NULL)) return false;

    switch (n->nmhdr.code) {
        case SCN_KEY:
            input_handle_key(n->ch);
            return true;
        default:
            return false;
    }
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
    if (tv && tv->hwnd && IsWindow(tv->hwnd)) SendMessageW(tv->hwnd, WM_PAINT, 0, 0);
}

/* The pane's key map reads the modifier state of a physical keyboard, so a
   key injected into the pane is not fully under the caller's control. The
   commands behind those keys are: same effect, no keyboard involved. */
void test_textview_send_command(TextView* tv, unsigned int command)
{
    sci(tv, command, 0, 0);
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
    if (tv && tv->hwnd && IsWindow(tv->hwnd)) SetFocus(tv->hwnd);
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
    doc.data = heap_alloc(len + 1);
    if (!doc.data) return doc;

    if (len > 0) sci(tv, SCI_GETTEXT, (uptr_t)len, (sptr_t)(intptr_t) doc.data);
    doc.data[len] = 0;
    doc.len = len;
    return doc;
}
