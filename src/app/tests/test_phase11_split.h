#ifndef APP_TESTS_TEST_PHASE11_SPLIT_H
#define APP_TESTS_TEST_PHASE11_SPLIT_H

#include "test_core.h"

/* --------------------------------------------------------------------------
   Phase 11 (text media and the split-screen unit) is tested from three files:
   test_phase11_text.c loading a .txt and showing it in the Scintilla pane,
   test_phase11_split.c the unit itself - pairing, layouts, the separator and
   the description pane - and test_phase11_backdrop.c the panes of a unit and the
   media objects that fill them while one side is still decoding.
   -------------------------------------------------------------------------- */

extern const Test phase11_tests[];          /* T11.1 - T11.12, T11.23, T11.31, T11.32 */
extern const Test phase11_split_tests[];    /* T11.13 - T11.22, T11.24 - T11.30 */
extern const Test phase11_backdrop_tests[]; /* T11.33 - T11.36 */

#endif
