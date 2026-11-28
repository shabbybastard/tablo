#pragma once

#include <cstddef>

#include "core/app_state.h"

namespace tablo {

/** Polls the local OpenCode status-page proxy. Only the net task may use it. */
class OpenCodeClient {
 public:
  OpenCodeClient() = default;
  OpenCodeClient(const OpenCodeClient&) = delete;
  OpenCodeClient& operator=(const OpenCodeClient&) = delete;

  bool poll(const char* url, const char* token, OpenCodeInfo& info,
            char* error, size_t error_cap);
};

}  // namespace tablo
