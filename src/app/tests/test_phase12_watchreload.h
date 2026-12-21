#ifndef APP_TESTS_TEST_PHASE12_WATCHRELOAD_H
#define APP_TESTS_TEST_PHASE12_WATCHRELOAD_H

#include "test_core.h"

/* --------------------------------------------------------------------------
   Phase 12: change monitoring of the file on screen, "Copy reference" - what the
   clipboard gets - "Move to trash", which hands the unit on screen to the Recycle
   Bin, and "Reload", which reads the unit on screen from the start again.
   -------------------------------------------------------------------------- */

extern const Test phase12_watch_tests[];      /* T12.1 - T12.9 */
extern const Test phase12_reference_tests[];  /* T12.10 - T12.15, T12.29 - T12.30 */
extern const Test phase12_trash_tests[];      /* T12.16 - T12.21 */
extern const Test phase12_reload_tests[];     /* T12.22 - T12.28 */

#endif
