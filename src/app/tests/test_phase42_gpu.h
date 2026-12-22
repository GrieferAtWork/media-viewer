#ifndef APP_TESTS_TEST_PHASE42_GPU_H
#define APP_TESTS_TEST_PHASE42_GPU_H

#include "test_core.h"

/* Phase 42 (hardware-accelerated media rendering): the media rect is a child
   window of its own, presented through a Direct3D swap chain; pan, zoom and
   scaling happen on the device, the media's pixels live only there, and every
   overlay, band and backdrop keeps being painted by the CPU composite. */

extern const Test phase42_gpu_tests[];

#endif /* APP_TESTS_TEST_PHASE42_GPU_H */
