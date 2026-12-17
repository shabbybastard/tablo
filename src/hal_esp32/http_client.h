#pragma once

#include <Arduino.h>

#include <cstddef>
#include <cstdint>

namespace tablo {

struct HttpResponse {
  int status = -1;
  String body;
};

/**
 * Options for one sequential HTTP(S) exchange. HTTPS uses the built-in CA
 * bundle and is never parallel. `authorization` is a ready "scheme value"
 * header; Basic Auth (`username`/`password`) and `bearer_token` are shorthands
 * for the common cases.
 */
struct HttpRequestOptions {
  const char* method = "GET";  // "GET" or "POST"
  const char* body = nullptr;
  size_t body_len = 0;
  const char* content_type = nullptr;
  const char* username = nullptr;
  const char* password = nullptr;
  const char* bearer_token = nullptr;
  const char* authorization = nullptr;
  const char* header_name = nullptr;
  const char* header_value = nullptr;
  const char* capture_header = nullptr;
  uint16_t connect_timeout_ms = 6000;
  uint16_t read_timeout_ms = 8000;
  size_t max_body = 16384;
  /** Follow 3xx redirects; OTA explicitly disables redirects. */
  bool allow_redirects = true;
};

/**
 * Perform one request and read a bounded response body. Returns true when the
 * HTTP exchange itself completed (any status code), so callers must inspect
 * `out.status`. Transport and body-read failures return false.
 *
 * When `options.capture_header` is set, its response value is copied into
 * `captured_header` after the response headers are read (used for the
 * Transmission 409 session-id handshake).
 */
bool http_request(const String& url, const HttpRequestOptions& options,
                  HttpResponse& out, char* captured_header = nullptr,
                  size_t capture_cap = 0);

/** Backwards-compatible GET helper for weather and OTA. */
bool http_get(const String& url, size_t max_body, HttpResponse& out);

}  // namespace tablo
