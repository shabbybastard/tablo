#include "opencode_status.h"

#include <cstring>

#include "json.h"

namespace tablo {
namespace {

void copy_text(char* dst, size_t cap, const char* src) {
  if (dst == nullptr || cap == 0) return;
  if (src == nullptr) src = "";
  size_t n = 0;
  while (*src != '\0' && n + 1 < cap) {
    unsigned char c = static_cast<unsigned char>(*src++);
    if (c < 0x20 || c == 0x7F) c = ' ';
    dst[n++] = static_cast<char>(c);
  }
  dst[n] = '\0';
}

void read_component(const JsonDoc& doc, const char* key, char* out,
                    size_t cap) {
  if (!doc.get_string(key, out, cap) || out[0] == '\0') {
    copy_text(out, cap, "unknown");
  }
}

int clamp_percent(long value) {
  if (value < 0) return 0;
  if (value > 100) return 100;
  return static_cast<int>(value);
}

bool read_meter_value(const JsonDoc& doc, const char* path, long& value) {
  return doc.get_int_exact(path, value) || doc.get_int(path, value);
}

bool read_remaining(const JsonDoc& doc, const char* path,
                    OpenCodeUsageMeter& meter) {
  long value = 0;
  if (read_meter_value(doc, path, value)) {
    meter.remaining_pct = static_cast<uint8_t>(clamp_percent(value));
    meter.valid = true;
    return true;
  }
  return false;
}

bool read_used_percent(const JsonDoc& doc, const char* path,
                       OpenCodeUsageMeter& meter) {
  long value = 0;
  if (read_meter_value(doc, path, value)) {
    meter.remaining_pct = static_cast<uint8_t>(100 - clamp_percent(value));
    meter.valid = true;
    return true;
  }
  return false;
}

}  // namespace

bool opencode_parse_status(const char* json, size_t len, OpenCodeInfo& out) {
  JsonDoc doc;
  if (!doc.parse(json, len)) return false;

  char overall[sizeof(out.overall)] = {};
  const int status_len = doc.get_string_length("status");
  if (status_len <= 0) {
    return false;
  }
  OpenCodeInfo info = out;
  if (status_len >= static_cast<int>(sizeof(overall))) {
    copy_text(info.overall, sizeof(info.overall), "unknown");
  } else if (!doc.get_string("status", overall, sizeof(overall)) ||
             overall[0] == '\0') {
    return false;
  } else {
    copy_text(info.overall, sizeof(info.overall), overall);
  }
  info.stale = false;
  doc.get_bool("stale", info.stale);
  info.peak = false;
  doc.get_bool("peak", info.peak);

  read_component(doc, "components.inference", info.components[0],
                 sizeof(info.components[0]));
  read_component(doc, "components.go", info.components[1],
                 sizeof(info.components[1]));

  static const char* const kRemainingPaths[kOpenCodeUsageMeterCount] = {
      "usage.rolling.remaining",
      "usage.weekly.remaining",
      "usage.monthly.remaining",
  };
  static const char* const kUsedPaths[kOpenCodeUsageMeterCount] = {
      "usage.rolling.percent",
      "usage.weekly.percent",
      "usage.monthly.percent",
  };
  for (size_t i = 0; i < kOpenCodeUsageMeterCount; ++i) {
    OpenCodeUsageMeter meter;
    if (!read_remaining(doc, kRemainingPaths[i], meter)) {
      read_used_percent(doc, kUsedPaths[i], meter);
    }
    info.usage[i] = meter;
  }

  out = info;
  return true;
}

uint8_t opencode_used_percent(uint8_t remaining_pct) {
  if (remaining_pct > 100U) remaining_pct = 100U;
  return static_cast<uint8_t>(100U - remaining_pct);
}

}  // namespace tablo
