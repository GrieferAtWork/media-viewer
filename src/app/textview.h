#ifndef APP_TEXTVIEW_H
#define APP_TEXTVIEW_H

#include "definc.h"
//

#include <windows.h>

#ifndef APP_WINDOW_FWD
#define APP_WINDOW_FWD
typedef struct Window Window;   /* opaque: the object window.c defines */
#endif /* APP_WINDOW_FWD */

#include <stdbool.h>

#include "../external/scintilla/include/Scintilla.h"

#include "loader.h"   /* TextDoc */

/* --------------------------------------------------------------------------
    textview.c - one Scintilla text pane.

    A pane is a `TextView`: the caller owns the storage - embedded in its own
    struct or on the stack - and this module fills it. Every piece of the pane's
    state - the child window handle, Scintilla's direct-call function, whether
    it holds a document, whether it is shown - is inside that object, so any
    number of panes can exist in the same process at the same time. The module
    has no state of its own beyond a lock and a counter of live panes: with the
    first pane Scintilla's window classes are registered, with the last one they
    are released.

    The component that shows a document owns its pane: it declares the object,
    initializes it, and hands the window's messages to it.

    | entry point                 | what it does                             |
    |-----------------------------|----------------------------------------|
    | textview_init             | fill caller-provided storage for a pane |
    | textview_fini             | close the pane window, end the instance |
    | textview_set_text         | put a document in the pane             |
    | textview_has_document     | whether the pane currently holds one   |
    | textview_layout           | show the pane over a client-area rect  |
    | textview_hide             | destroy the pane window, keep the object |
    | textview_selection_range  | the main selection as line/column bounds |
    | textview_caret_line       | the line the caret is on, 0 with no caret |
    | test_textview_is_showing       | the pane is visible and holds text     |
    | textview_is_focused       | the pane is the focused window         |
    | textview_handle_notify    | a notification this pane sent          |
    | textview_forward_message  | a window message sent on to the pane   |

    The pane window is created for the first document and destroyed by
    textview_hide(); the object survives, so a later document reopens the window
    without allocating a new pane. Its window procedure is subclassed: the extra
    mouse buttons are the application's gestures, not editor input.
    -------------------------------------------------------------------------- */

/* One pane. Its storage belongs to the owner; every member is private to
   textview.c, hence the leading underscore. All-zero storage is a pane that
   has not been initialized; `_owner_window` is NULL until textview_init succeeds.
   The members belong to the thread that owns the parent window: the pane
   window and everything hanging off it lives and dies there. */
typedef struct TextView {
    HWND        _hwnd;      /* [0..1] [owned] the pane window; NULL while the pane is hidden */
    Window*     _owner_window; /* [1..1] [const] the window the pane is a child of */
    WNDPROC     _base_proc; /* [0..1] [valid_if(_hwnd)] Scintilla's own window procedure,
                               saved when the pane window is created          */
    SciFnDirect _fn;        /* [0..1] [valid_if(_hwnd)] Scintilla's direct call for this pane */
    sptr_t      _ptr;       /* [0..1] [valid_if(_fn)] the pointer that direct call needs */
    bool        _has_text;  /* [valid_if(_hwnd)] the pane holds a document     */
    bool        _visible;   /* [valid_if(_hwnd)] the pane window is shown      */
} TextView;

/* Initialize `tv` as a pane whose parent is `owner_window`, opening its window
   and registering Scintilla's classes when it is the first pane of the process.
   false when either step fails; `tv` is left zeroed then. */
bool textview_init(TextView* tv, Window* owner_window);

/* Close the pane window and end the instance, releasing Scintilla's classes when
   this was the last live pane. Storage whose pane never opened holds no window to
   close. */
void textview_fini(TextView* tv);

/* Replace the pane's document. false when the pane window could not be opened. */
bool textview_set_text(TextView* tv, const TextDoc* doc);

/* A WM_NOTIFY sent by this pane: keys Scintilla did not consume are dispatched
   like a WM_KEYDOWN of the main window. true when the notification was used. */
bool textview_handle_notify(const TextView* tv, LPARAM lp);

/* Send a message the parent window received on to this pane. */
void textview_forward_message(TextView* tv, UINT msg, WPARAM wp, LPARAM lp);

/* True while the pane holds a document, shown or not. */
bool textview_has_document(const TextView* tv);

/* Show the pane over the client-area rect (x,y,w,h), or unload it when it holds
   no document. */
void textview_layout(TextView* tv, int x, int y, int w, int h);

/* Destroy the pane window and return focus to the parent. The object stays
   usable: the next document opens the window again. */
void textview_hide(TextView* tv);

/* Give focus back to the parent window: the keystrokes go to the application
   again, not to the pane. */
void textview_clear_focus(TextView* tv);

bool textview_is_focused(const TextView* tv);

/* The pane's position for a reference: the main selection as 1-based
   line/column bounds, ordered so (lno1,col1) is the earlier end. false when
   nothing is selected. The line the caret sits on is 1-based too; 0 means no
   caret is showing - the pane is hidden, holds no document or is not focused. */
bool textview_selection_range(const TextView* tv, int* lno1, int* col1,
                              int* lno2, int* col2);
int  textview_caret_line(const TextView* tv);

/* The pane window, or NULL while it is hidden. */
HWND textview_handle(const TextView* tv);



#ifndef WITHOUT_TESTS
/* How many panes are alive. */
int test_textview_instance_count(void);

bool test_textview_is_showing(const TextView* tv);

int  test_textview_line_count(const TextView* tv);
int  test_textview_number_margin(const TextView* tv);
TextDoc test_textview_text(const TextView* tv);   /* heap copy, caller frees */
void  test_textview_focus(TextView* tv);
void  test_textview_clear_focus(TextView* tv);

/* Wrapping, scrolling and the caret. Wrapping is computed while the pane draws,
   so display-line counts need test_textview_paint() first. */
bool test_textview_wraps_words(const TextView* tv);   /* SC_WRAP_WORD is in effect */
void test_textview_paint(TextView* tv);               /* make the pane lay its text out */
int  test_textview_display_lines(const TextView* tv); /* rows the document occupies, wraps included */
int  test_textview_first_visible_line(const TextView* tv);
void test_textview_scroll_to_line(TextView* tv, int line);
void test_textview_send_command(TextView* tv, unsigned int command); /* a command the pane runs for a key it handles */
void test_textview_set_caret(TextView* tv, int position);            /* caret at a document position, nothing selected */
void test_textview_select(TextView* tv, int from, int to);           /* select the document range [from,to) */
int  test_textview_caret_line(const TextView* tv);
int  test_textview_caret_column(const TextView* tv);
bool test_textview_line_highlight_on(const TextView* tv);
int  test_textview_highlight_colour(const TextView* tv);   /* the caret line's back colour */
int  test_textview_document_colour(const TextView* tv);    /* the document's own back colour */
#endif // !WITHOUT_TESTS
#endif
