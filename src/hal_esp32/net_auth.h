#pragma once

#include <Arduino.h>

#include <cstddef>
#include <cstring>
#include <string>

#include "core/net_auth_core.h"

namespace tablo {
namespace net_auth {

inline std::string to_std(const String& value) {
  return std::string(value.c_str(), value.length());
}

/** Constant-time comparison for equal-length tokens/CSRF values. */
inline bool constant_time_equals(const char* a, size_t a_len, const char* b,
                                 size_t b_len) {
  return net_auth_core::constant_time_equals(a, a_len, b, b_len);
}

inline bool constant_time_equals(const String& a, const char* b) {
  if (b == nullptr) return false;
  return net_auth_core::constant_time_equals(a.c_str(), a.length(), b,
                                             std::strlen(b));
}

inline bool constant_time_equals(const String& a, const String& b) {
  return net_auth_core::constant_time_equals(a.c_str(), a.length(), b.c_str(),
                                             b.length());
}

inline bool all_digits(const String& value) {
  return net_auth_core::all_digits(to_std(value));
}

/** Canonical hostname/IP: no brackets, lower-case, IPv6 zone stripped. */
inline String normalize_host_token(String value) {
  return String(
      net_auth_core::normalize_host_token(to_std(value)).c_str());
}

inline bool parse_authority_host(const String& authority, String& host_out) {
  std::string host;
  if (!net_auth_core::parse_authority_host(to_std(authority), host)) {
    return false;
  }
  host_out = String(host.c_str());
  return true;
}

inline String origin_host(const String& origin) {
  return String(net_auth_core::origin_host(to_std(origin)).c_str());
}

}  // namespace net_auth
}  // namespace tablo
