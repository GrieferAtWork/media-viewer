// Copyright (c) the JPEG XL Project Authors. All rights reserved.
//
// Use of this source code is governed by a BSD-style
// license that can be found in the LICENSE file.

// Library messages are kept in a per-thread slot instead of being written to
// standard error, so the application that links the library can report them.

#include <cstdarg>
#include <string>
#include <vector>

#include "lib/jxl/base/compiler_specific.h"

namespace jxl {

// The message last reported on this thread. Empty after JxlClearDebugMessage.
static thread_local std::string last_message;

void DebugMessage(const char* format, va_list args) {
  char small[256];
  va_list probe;
  va_copy(probe, args);
  int wanted = vsnprintf(small, sizeof(small), format, probe);
  va_end(probe);

  std::string message;
  if (wanted > 0) {
    if (static_cast<size_t>(wanted) < sizeof(small)) {
      message.assign(small, static_cast<size_t>(wanted));
    } else {
      std::vector<char> big(static_cast<size_t>(wanted) + 1);
      vsnprintf(big.data(), big.size(), format, args);
      message.assign(big.data(), static_cast<size_t>(wanted));
    }
  }

  // The callers prefix every message with "<file>:<line>: ".
  while (!message.empty() && (message.back() == '\n' || message.back() == '\r')) {
    message.pop_back();
  }
  last_message = std::move(message);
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
  return jxl::last_message.c_str();
}

extern "C" void JxlClearDebugMessage() { jxl::last_message.clear(); }
