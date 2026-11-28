#pragma once

#include <cstddef>
#include <cstdint>

#include "core/app_state.h"

namespace tablo {

/** Build the session-stats RPC request body. */
size_t transmission_build_stats_request(char* out, size_t cap);

/** Build the torrent-get request body for recently active torrents. */
size_t transmission_build_torrent_request(char* out, size_t cap);

/** Parse session-stats into speeds and active/queued counters. */
bool transmission_parse_session_stats(const char* json, size_t len,
                                      TransmissionInfo& out);

/** Parse torrent-get and keep the first downloading torrent. */
bool transmission_parse_torrents(const char* json, size_t len,
                                 TransmissionInfo& out);

}  // namespace tablo
