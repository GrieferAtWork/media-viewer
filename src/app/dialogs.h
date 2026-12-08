#ifndef APP_DIALOGS_H
#define APP_DIALOGS_H

#include "definc.h"

#include <windows.h>
#include <stdbool.h>

/* --------------------------------------------------------------------------
   dialogs.c - the standard comdlg32 pickers, reached through LoadLibrary the
   first time a control asks for one. A picker returns false when it could not
   be opened or was cancelled; util_last_error() then holds the reason.
   -------------------------------------------------------------------------- */

bool dialog_pick_color(HWND owner, COLORREF current, COLORREF* out);
bool dialog_pick_font(HWND owner, const char* current_face, char** out_face);

#ifndef WITHOUT_TESTS
int      test_dialog_color_count(void);          /* pickers the code asked for     */
HWND     test_dialog_color_owner(void);          /* the window they were opened on */
COLORREF test_dialog_color_current(void);        /* the colour they started with   */
void     test_dialog_answer_color(COLORREF rgb); /* what the recorded picker returns */

int      test_dialog_font_count(void);
HWND     test_dialog_font_owner(void);
char*    test_dialog_font_current(void);         /* heap allocated                 */
void     test_dialog_answer_font(const char* face);
#endif // !WITHOUT_TESTS
#endif
