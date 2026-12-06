#ifndef MOCK_LOADER_H
#define MOCK_LOADER_H

#include "loader_api.h"

/* Mock-only introspection: whether the context still owns its retained frame 0.
   Used by the consumer demo to prove the ownership rule of first(). */
bool mock_first_retained(const LoaderCtx* ctx);

#endif
