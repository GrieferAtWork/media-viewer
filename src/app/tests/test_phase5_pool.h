#ifndef APP_TESTS_TEST_PHASE5_POOL_H
#define APP_TESTS_TEST_PHASE5_POOL_H

#include "test_core.h"

/* --------------------------------------------------------------------------
   test_phase5_pool.c - the loader worker pool: claiming, parking, and the
   idle timeout that retires a parked worker.

   T5.17  a parked worker leaves the pool and ends when no claim arrives
          within loader-thread-worker-timeout-ms
   T5.18  inside that timeout a parked worker stays in the pool and is claimed
          by the next load
   -------------------------------------------------------------------------- */

extern const Test phase5_pool_tests[];

#endif
