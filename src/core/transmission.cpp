#include "transmission.h"

#include <cstddef>
#include <cstdint>
#include <cstring>
#include <limits>

#include "json.h"

namespace tablo {
namespace {

size_t copy_request(char* out, size_t cap, const char* text) {
  if (out == nullptr || cap == 0 || text == nullptr) {
    return 0;
  }
  const size_t len = std::strlen(text);
  if (len + 1 > cap) {
    out[0] = '\0';
    return 0;
  }
  std::memcpy(out, text, len + 1);
  return len;
}

uint16_t clamp_uint16(uint64_t value) {
  return value > std::numeric_limits<uint16_t>::max()
             ? std::numeric_limits<uint16_t>::max()
             : static_cast<uint16_t>(value);
}

uint32_t clamp_uint32(uint64_t value) {
  return value > std::numeric_limits<uint32_t>::max()
             ? std::numeric_limits<uint32_t>::max()
             : static_cast<uint32_t>(value);
}

}  // namespace

size_t transmission_build_stats_request(char* out, size_t cap) {
  return copy_request(out, cap, R"json({"method":"session-stats"})json");
}

size_t transmission_build_torrent_request(char* out, size_t cap) {
  return copy_request(
      out, cap,
      R"json({"method":"torrent-get","arguments":{"ids":"recently-active","fields":["name","status","sizeWhenDone","leftUntilDone","downloadSpeed","uploadSpeed"]}})json");
}

bool transmission_parse_session_stats(const char* json, size_t len,
                                      TransmissionInfo& out) {
  JsonDoc doc;
  if (!doc.parse(json, len) || !doc.has("arguments")) {
    return false;
  }

  uint64_t active = 0;
  uint64_t torrents = 0;
  uint64_t down = 0;
  uint64_t up = 0;
  bool any = false;
  any = doc.get_uint64("arguments.activeTorrentCount", active) || any;
  any = doc.get_uint64("arguments.torrentCount", torrents) || any;
  any = doc.get_uint64("arguments.downloadSpeed", down) || any;
  any = doc.get_uint64("arguments.uploadSpeed", up) || any;
  if (!any) {
    return false;
  }

  TransmissionInfo info = out;
  info.active = clamp_uint16(active);
  info.queued = torrents > active ? clamp_uint16(torrents - active) : 0;
  info.down_bps = clamp_uint32(down);
  info.up_bps = clamp_uint32(up);
  out = info;
  return true;
}

bool transmission_parse_torrents(const char* json, size_t len,
                                 TransmissionInfo& out) {
  JsonDoc doc;
  if (!doc.parse(json, len) || !doc.has("arguments")) {
    return false;
  }

  const int count = doc.array_size("arguments.torrents");
  if (count < 0) {
    return false;
  }
  if (count == 0) {
    TransmissionInfo empty = out;
    empty.torrent_name[0] = '\0';
    empty.downloaded_bytes = 0;
    empty.total_bytes = 0;
    empty.progress_pct = 0;
    empty.torrent_valid = false;
    out = empty;
    return true;
  }

  int chosen = -1;
  for (int i = 0; i < count; ++i) {
    long status = 0;
    const bool has_status =
        doc.get_int_at("arguments.torrents", i, "status", status);
    // Only an actively downloading torrent belongs on the dashboard. Seeding,
    // paused, checking and queued torrents must not leave a stale name/progress.
    if (has_status && status == 4) {
      chosen = i;
      break;
    }
  }

  if (chosen < 0) {
    TransmissionInfo empty = out;
    empty.torrent_name[0] = '\0';
    empty.downloaded_bytes = 0;
    empty.total_bytes = 0;
    empty.progress_pct = 0;
    empty.torrent_valid = false;
    out = empty;
    return true;
  }

  uint64_t size = 0;
  uint64_t left = 0;
  doc.get_uint64_at("arguments.torrents", chosen, "sizeWhenDone", size);
  doc.get_uint64_at("arguments.torrents", chosen, "leftUntilDone", left);

  const uint64_t downloaded = size > left ? size - left : 0;
  uint32_t progress = 0;
  if (size > 0) {
    const double pct =
        static_cast<double>(downloaded) * 100.0 / static_cast<double>(size);
    if (pct >= 100.0) {
      progress = 100;
    } else if (pct > 0.0) {
      progress = static_cast<uint32_t>(pct);
    }
  }

  TransmissionInfo info = out;
  doc.get_string_at("arguments.torrents", chosen, "name", info.torrent_name,
                    sizeof(info.torrent_name));
  info.total_bytes = size;
  info.downloaded_bytes = downloaded;
  info.progress_pct = static_cast<uint8_t>(progress);
  info.torrent_valid = true;
  out = info;
  return true;
}

}  // namespace tablo
