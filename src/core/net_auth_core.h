#pragma once

#include <cctype>
#include <cstddef>
#include <string>

namespace tablo {
namespace net_auth_core {

/** Constant-time comparison for equal-length tokens/CSRF values. */
inline bool constant_time_equals(const char* a, size_t a_len, const char* b,
                                 size_t b_len) {
  if (a == nullptr || b == nullptr || a_len != b_len) return false;
  unsigned char diff = 0;
  for (size_t i = 0; i < a_len; ++i) {
    diff |= static_cast<unsigned char>(a[i]) ^
            static_cast<unsigned char>(b[i]);
  }
  return diff == 0;
}

inline bool all_digits(const std::string& value) {
  if (value.empty()) return false;
  for (char c : value) {
    if (c < '0' || c > '9') return false;
  }
  return true;
}

inline std::string trim_ascii(const std::string& value) {
  size_t begin = 0;
  size_t end = value.size();
  while (begin < end &&
         std::isspace(static_cast<unsigned char>(value[begin])) != 0) {
    ++begin;
  }
  while (end > begin &&
         std::isspace(static_cast<unsigned char>(value[end - 1])) != 0) {
    --end;
  }
  return value.substr(begin, end - begin);
}

inline std::string ascii_lower(std::string value) {
  for (char& c : value) {
    if (c >= 'A' && c <= 'Z') c = static_cast<char>(c - 'A' + 'a');
  }
  return value;
}

/** Canonical hostname/IP: no brackets, lower-case, IPv6 zone stripped. */
inline std::string normalize_host_token(const std::string& input) {
  std::string value = trim_ascii(input);
  if (value.size() >= 2 && value.front() == '[' && value.back() == ']') {
    value = value.substr(1, value.size() - 2);
  }
  const size_t zone = value.find('%');
  if (zone != std::string::npos && zone > 0) value.resize(zone);
  value = ascii_lower(value);
  while (value.size() > 1 && value.back() == '.') value.pop_back();
  return value;
}

/**
 * Parse Host/Origin authority into a canonical host:
 *   "192.0.2.1:80"         -> "192.0.2.1"
 *   "tablo.local"          -> "tablo.local"
 *   "[fe80::1%25eth0]:80"  -> "fe80::1"
 * Bare IPv6 literals without brackets are rejected as ambiguous.
 */
inline bool parse_authority_host(const std::string& input,
                                 std::string& host_out) {
  const std::string value = trim_ascii(input);
  if (value.empty()) return false;
  std::string host;
  if (value[0] == '[') {
    const size_t close = value.find(']');
    if (close == std::string::npos || close <= 1) return false;
    host = value.substr(1, close - 1);
    if (close + 1 < value.size()) {
      if (value[close + 1] != ':') return false;
      if (!all_digits(value.substr(close + 2))) return false;
    }
  } else {
    const size_t first = value.find(':');
    const size_t last = value.rfind(':');
    if (first != std::string::npos && first != last) return false;
    if (last != std::string::npos) {
      if (last == 0) return false;
      host = value.substr(0, last);
      if (!all_digits(value.substr(last + 1))) return false;
    } else {
      host = value;
    }
  }
  host = normalize_host_token(host);
  if (host.empty()) return false;
  host_out = host;
  return true;
}

inline std::string origin_host(const std::string& origin) {
  if (origin.empty() || origin == "null") return "";
  const size_t scheme = origin.find("://");
  if (scheme == std::string::npos || scheme == 0) return "";
  std::string authority = origin.substr(scheme + 3);
  const size_t slash = authority.find('/');
  if (slash != std::string::npos) authority.resize(slash);
  const size_t query = authority.find('?');
  if (query != std::string::npos) authority.resize(query);
  const size_t hash = authority.find('#');
  if (hash != std::string::npos) authority.resize(hash);
  std::string host;
  if (!parse_authority_host(authority, host)) return "";
  return host;
}

}  // namespace net_auth_core
}  // namespace tablo
