#ifndef APP_TESTS_TEST_PHASE12_H
#define APP_TESTS_TEST_PHASE12_H

#include "test_core.h"

/* --------------------------------------------------------------------------
   Phase 12: "Copy reference" - what the clipboard gets - "Move to trash",
   which hands the unit on screen to the Recycle Bin, and "Reload", which reads
   the unit on screen from the start again.
   -------------------------------------------------------------------------- */

extern const Test phase12_reference_tests[];  /* T12.1 - T12.6  */
extern const Test phase12_trash_tests[];      /* T12.7 - T12.12 */
extern const Test phase12_reload_tests[];     /* T12.13 - T12.19 */

#endif
