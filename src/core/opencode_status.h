#pragma once

#include <cstddef>

#include "core/app_state.h"

namespace tablo {

/**
 * Parse the compact OpenCode status-page response served by the local proxy:
 *
 * {
 *   "status": "degraded",
 *   "stale": false,
 *   "components": {
 *     "inference": "operational",
 *     "go": "operational"
 *   },
 *   "usage": {
 *     "rolling": {"remaining": 70},
 *     "weekly": {"remaining": 50},
 *     "monthly": {"remaining": 35}
 *   }
 * }
 *
 * `usage.*.remaining` is the remaining limit (100 = nothing used). For
 * compatibility the parser also accepts the upstream `percent` field, which
 * counts used allowance instead. The full upstream /api/status response is
 * intentionally not parsed on the device: it is ~90 KB and includes a large
 * incident history.
 */
bool opencode_parse_status(const char* json, size_t len, OpenCodeInfo& out);

}  // namespace tablo
