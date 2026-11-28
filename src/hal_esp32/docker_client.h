#pragma once

#include <cstddef>

#include "core/app_state.h"

namespace tablo {

/**
 * Polls the Docker Engine HTTP API directly (list + info + best-effort stats).
 * Only the net task may use this class; requests are sequential.
 */
class DockerClient {
 public:
  DockerClient() = default;
  DockerClient(const DockerClient&) = delete;
  DockerClient& operator=(const DockerClient&) = delete;

  /**
   * Fill `info` with the current container list and resource usage. The
   * selection is applied before stats are fetched, so CPU/RAM describe the
   * containers shown on the dashboard. On success the old container data is
   * replaced; on failure `info` keeps its previous contents and `error`
   * receives a short UI-ready message.
   */
  bool poll(const char* base_url, const char* token,
            const char* const* selected, uint8_t selected_count,
            DockerInfo& info, char* error, size_t error_cap);
};

}  // namespace tablo
