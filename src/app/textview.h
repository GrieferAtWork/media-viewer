#ifndef APP_TEXTVIEW_H
#define APP_TEXTVIEW_H

#include "definc.h"
//

#include <windows.h>
#include <stdbool.h>

#include "loader.h"   /* TextDoc */

/* --------------------------------------------------------------------------
    textview.c - the text pane.

    A Scintilla window (GDI surface, class "Scintilla") is a child of the main
    window and is the only thing that renders .txt media. All of its state -
    the pane handle, its direct-call function, whether it holds a document -
    lives here, so a split-screen layout can place it next to an image without
    touching either side's state.

    | entry point              | what it does                                   |
    |--------------------------|-----------------------------------------------|
    | textview_set_text        | put a document in the pane                    |
    | textview_has_document    | whether the pane currently holds one          |
    | textview_layout          | show the pane over a client-area rect         |
    | textview_hide            | destroy it, giving focus back to the window   |
    | textview_is_focused      | whether the pane is the focused window        |
    | textview_handle_notify   | a notification the pane sent to the window    |
    | textview_forward_message | a window message sent on to the pane          |

    The pane is created for the first text media and destroyed when the media on
    screen is no longer text, so nothing of it stays resident while it is unused.
    Its window procedure is subclassed: the extra mouse buttons are the
    application's gestures, not editor input.
    -------------------------------------------------------------------------- */

/* Replace the pane's document. false when the pane could not be created. */
bool textview_set_text(const TextDoc* doc);

/* A WM_NOTIFY sent by the pane: keys Scintilla did not consume are dispatched
   like a WM_KEYDOWN of the main window. true when the notification was used. */
bool textview_handle_notify(LPARAM lp);

/* Send a message the main window received on to the pane, when one exists. */
void textview_forward_message(UINT msg, WPARAM wp, LPARAM lp);

/* True while the pane holds a document, shown or not. */
bool textview_has_document(void);

/* Show the pane over the client-area rect (x,y,w,h), or unload it when it holds
   no document. */
void textview_layout(int x, int y, int w, int h);

/* Unload the pane and return focus to the main window. */
void textview_hide(void);

/* Give focus back to the main window: the keystrokes go to the application
   again, not to the pane. */
void textview_clear_focus(void);

bool textview_is_showing(void);
bool textview_is_focused(void);

void textview_shutdown(void);

/* --------------------------------------------------- self-test observables --- */

HWND test_textview_handle(void);
int  test_textview_line_count(void);
int  test_textview_number_margin(void);
TextDoc test_textview_text(void);      /* heap copy of the document, caller frees */
void  test_textview_focus(void);
void  test_textview_clear_focus(void);

/* Wrapping, scrolling and the caret. Wrapping is computed while the pane draws,
   so display-line counts need test_textview_paint() first. */
bool test_textview_wraps_words(void);      /* SC_WRAP_WORD is in effect */
void test_textview_paint(void);            /* make the pane lay its text out */
int  test_textview_display_lines(void);    /* rows the document occupies, wraps included */
int  test_textview_first_visible_line(void);
void test_textview_scroll_to_line(int line);
void test_textview_send_key(unsigned int vk);/* a key delivered to the pane itself */
int  test_textview_caret_line(void);
int  test_textview_caret_column(void);
bool test_textview_line_highlight_on(void);
int  test_textview_highlight_colour(void);   /* the caret line's back colour */
int  test_textview_document_colour(void);    /* the document's own back colour */

#endif
