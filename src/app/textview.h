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

    | entry point            | what it does                                     |
    |------------------------|--------------------------------------------------|
    | textview_set_text      | put a document in the pane                       |
    | textview_has_document  | whether the pane currently holds one             |
    | textview_layout        | show the pane over a client-area rect            |
    | textview_hide          | hide it, giving keyboard focus back to the window|
    | textview_is_focused    | whether the pane is the focused window           |

    The pane is created on the first text media and destroyed with the window.
    It is never given focus by the application: focus arrives when the user
    clicks it. Keystrokes the pane consumes itself (caret movement) never reach
    the application; the ones it does not are reported by WM_NOTIFY/SCN_KEY and
    run the usual bindings.
    -------------------------------------------------------------------------- */

/* Replace the pane's document. false when the pane could not be created. */
bool textview_set_text(const TextDoc* doc);

/* A WM_NOTIFY sent by the pane: keys Scintilla did not consume are dispatched
   like a WM_KEYDOWN of the main window. true when the notification was used. */
bool textview_handle_notify(LPARAM lp);

/* True while the pane holds a document, shown or not. */
bool textview_has_document(void);

/* Show the pane over the client-area rect (x,y,w,h), or hide it when it holds
   no document. */
void textview_layout(int x, int y, int w, int h);

/* Hide the pane and return focus to the main window. */
void textview_hide(void);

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

#endif
