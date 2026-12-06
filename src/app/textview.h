#ifndef APP_TEXTVIEW_H
#define APP_TEXTVIEW_H

#include "definc.h"
//

#include <windows.h>
#include <stdbool.h>

#include "loader.h"   /* TextDoc */

/* --------------------------------------------------------------------------
    textview.c - one Scintilla text pane.

    A pane is a heap object: `TextView*`. Every piece of its state - the child
    window handle, Scintilla's direct-call function, whether it holds a
    document, whether it is shown - is inside that object, so any number of
    panes can exist in the same process at the same time. The module has no
    state of its own beyond a lock and a counter of live panes: with the first
    pane Scintilla's window classes are registered, with the last one they are
    released.

    The component that shows a document owns its pane: it creates the object,
    keeps the pointer, and hands the window's messages to it.

    | entry point                 | what it does                             |
    |-----------------------------|----------------------------------------|
    | textview_create             | make a pane for a parent window        |
    | textview_destroy            | destroy the pane window and the object |
    | textview_set_text         | put a document in the pane             |
    | textview_has_document     | whether the pane currently holds one   |
    | textview_layout           | show the pane over a client-area rect  |
    | textview_hide             | destroy the pane window, keep the object |
    | textview_is_showing       | the pane is visible and holds text     |
    | textview_is_focused       | the pane is the focused window         |
    | textview_handle_notify    | a notification this pane sent          |
    | textview_forward_message  | a window message sent on to the pane   |

    The pane window is created for the first document and destroyed by
    textview_hide(); the object survives, so a later document reopens the window
    without allocating a new pane. Its window procedure is subclassed: the extra
    mouse buttons are the application's gestures, not editor input.
    -------------------------------------------------------------------------- */

typedef struct TextView TextView;

/* Make a pane whose parent window is `parent`. Registers Scintilla's window
   classes when it is the first pane of the process. NULL on failure, with the
   reason in util_last_error(). */
TextView* textview_create(HWND parent);

/* Destroy the pane window and the object. Releases Scintilla's classes when
   this was the last live pane. NULL is a no-op. */
void textview_destroy(TextView* tv);

/* How many panes are alive. */
int textview_instance_count(void);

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

bool textview_is_showing(const TextView* tv);
bool textview_is_focused(const TextView* tv);

/* The pane window, or NULL while it is hidden. */
HWND textview_handle(const TextView* tv);

/* --------------------------------------------------- self-test observables --- */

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
int  test_textview_caret_line(const TextView* tv);
int  test_textview_caret_column(const TextView* tv);
bool test_textview_line_highlight_on(const TextView* tv);
int  test_textview_highlight_colour(const TextView* tv);   /* the caret line's back colour */
int  test_textview_document_colour(const TextView* tv);    /* the document's own back colour */

#endif
