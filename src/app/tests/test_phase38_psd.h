#ifndef APP_TESTS_TEST_PHASE38_PSD_H
#define APP_TESTS_TEST_PHASE38_PSD_H

#include "../definc.h"
#include "test_core.h"

/* Phase 38 (PSD/PSB): libopenpsd parses the file, the handler composites the
   layers with the visibility the caller asks for, reports one entry per pixel
   layer in file order, and hands the flattened preview plane over as the
   thumbnail before the picture. */

extern const Test phase38_psd_tests[];

#endif /* APP_TESTS_TEST_PHASE38_PSD_H */
