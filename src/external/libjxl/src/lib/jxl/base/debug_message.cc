// Copyright (c) the JPEG XL Project Authors. All rights reserved.
//
// Use of this source code is governed by a BSD-style
// license that can be found in the LICENSE file.

// Library messages are kept in a per-thread slot instead of being written to
// standard error, so the application that links the library can report them.

#include <stdarg.h>
#include <stdlib.h>
#include <stdio.h>
#include <string.h>

#include "lib/jxl/base/compiler_specific.h"

namespace jxl {

static char* my_heap_format_v(const char* fmt, va_list ap)
{
    va_list ap2;
    va_copy(ap2, ap);
    int n = vsnprintf(NULL, 0, fmt, ap2);
    va_end(ap2);
    if (n < 0) return NULL;

    char* out = (char*)malloc((size_t)n + 1);
    if (!out) return NULL;
    vsnprintf(out, (size_t)n + 1, fmt, ap);
    return out;
}

// The message last reported on this thread. Empty after JxlClearDebugMessage.
static __declspec(thread) char *last_message = NULL;

void DebugMessage(const char* format, va_list args) {
  char* new_message = my_heap_format_v(format, args);
  if (new_message) {
    size_t len = strlen(new_message);
    while (len && (new_message[len - 1] == '\r' || new_message[len - 1] == '\n'))
      --len;
    new_message[len] = '\0';
  }
  free(last_message);
  last_message = new_message;
}

bool Debug(const char* format, ...) {
  va_list args;
  va_start(args, format);
  DebugMessage(format, args);
  va_end(args);
  return false;
}

}  // namespace jxl

extern "C" const char* JxlLastDebugMessage() {
  return jxl::last_message;
}

extern "C" void JxlClearDebugMessage() {
  free(jxl::last_message);
  jxl::last_message = NULL;
}
