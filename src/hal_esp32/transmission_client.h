#pragma once

#include <cstddef>

#include "core/app_state.h"

namespace tablo {

/**
 * Minimal Transmission RPC client. Keeps the X-Transmission-Session-Id between
 * polls and repeats one request after a 409 handshake. Only the net task may
 * use this class.
 */
class TransmissionClient {
 public:
  TransmissionClient() = default;
  TransmissionClient(const TransmissionClient&) = delete;
  TransmissionClient& operator=(const TransmissionClient&) = delete;

  /** Forget the RPC session after a Wi-Fi reconnect. */
  void reset();

  /**
   * Poll session-stats and torrent-get. On failure `info` keeps its previous
   * data; `error` receives a short UI-ready message.
   */
  bool poll(const char* base_url, const char* user, const char* password,
            TransmissionInfo& info, char* error, size_t error_cap);

 private:
  char session_id_[64] = {};
  char url_[160] = {};
};

}  // namespace tablo
