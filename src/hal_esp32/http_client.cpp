#include "http_client.h"

#include <HTTPClient.h>
#include <WiFiClient.h>
#include <WiFiClientSecure.h>

#include <cstdio>
#include <cstring>
#include <utility>

#include "core/settings_validate.h"
#include "core/version.h"
#include "log_ring.h"
#include "watchdog.h"

namespace tablo {
namespace {

/**
 * Sink for HTTPClient::writeToStream(). Decoding the body through the library
 * handles both Content-Length and chunked responses (Open-Meteo sends chunked),
 * while the limit keeps a bad URL from exhausting the heap.
 */
constexpr uint32_t kMaxBodyReadMs = 10000;

class LimitedBodyStream : public Stream {
 public:
  explicit LimitedBodyStream(size_t limit)
      : limit_(limit), started_ms_(millis()) {
    body_.reserve(limit_ < 4096 ? limit_ : 4096);
  }

  size_t write(uint8_t byte) override { return write(&byte, 1); }

  size_t write(const uint8_t* data, size_t size) override {
    // Returning 0 makes HTTPClient::writeToStreamDataBlock abort with a short
    // write instead of draining a slow or endless chunked response.
    if (truncated_ || body_.length() >= limit_ ||
        size > limit_ - body_.length() ||
        millis() - started_ms_ > kMaxBodyReadMs) {
      truncated_ = true;
      return 0;
    }
    body_.concat(reinterpret_cast<const char*>(data), size);
    return size;
  }

  int available() override { return 0; }
  int read() override { return -1; }
  int peek() override { return -1; }
  void flush() override {}

  String take_body() { return std::move(body_); }
  bool truncated() const { return truncated_; }

 private:
  String body_;
  size_t limit_;
  bool truncated_ = false;
  uint32_t started_ms_ = 0;
};

/** Hide userinfo and secret query values before logging. */
String redact_url(const String& url) {
  char safe[256] = {};
  redact_url_for_display(url.c_str(), safe, sizeof(safe));
  return String(safe);
}

}  // namespace

bool http_request(const String& url, const HttpRequestOptions& options,
                  HttpResponse& out, char* captured_header,
                  size_t capture_cap) {
  out = HttpResponse();
  if (captured_header != nullptr && capture_cap > 0) {
    captured_header[0] = '\0';
  }
  if (!url.startsWith("http://") && !url.startsWith("https://")) {
    LOGW("http: unsupported url %s", redact_url(url).c_str());
    return false;
  }
  // All HTTP(S) calls run on the blocking net-IO worker; keep its TWDT and
  // heartbeat fresh around potentially long TLS exchanges.
  watchdog_kick(WatchdogTask::NetPoll);
  const char* method = options.method != nullptr ? options.method : "GET";
  const bool post = std::strcmp(method, "POST") == 0;
  if (post && options.body == nullptr && options.body_len > 0) {
    LOGW("http: POST without body");
    return false;
  }

  WiFiClient plain;
  WiFiClientSecure secure;
  WiFiClient* stream_client = nullptr;
  HTTPClient http;
  http.setConnectTimeout(options.connect_timeout_ms != 0
                             ? options.connect_timeout_ms
                             : 6000);
  http.setTimeout(options.read_timeout_ms != 0 ? options.read_timeout_ms
                                               : 8000);
  const bool has_credentials =
      (options.authorization != nullptr && options.authorization[0] != '\0') ||
      (options.bearer_token != nullptr && options.bearer_token[0] != '\0') ||
      (options.username != nullptr && options.username[0] != '\0') ||
      (options.header_name != nullptr && options.header_name[0] != '\0');
  const bool follow_redirects = options.allow_redirects && !has_credentials;
  http.setFollowRedirects(follow_redirects ? HTTPC_STRICT_FOLLOW_REDIRECTS
                                            : HTTPC_DISABLE_FOLLOW_REDIRECTS);
  http.setReuse(false);
  http.setUserAgent(String("tablo/") + kFwVersion);

  bool begun = false;
  if (url.startsWith("https://")) {
    secure.setHandshakeTimeout(8);
    secure.useBuiltinCACertBundle();
    begun = http.begin(secure, url);
    stream_client = &secure;
  } else {
    begun = http.begin(plain, url);
    stream_client = &plain;
  }
  if (!begun) {
    LOGW("http: begin failed for %s", redact_url(url).c_str());
    return false;
  }

  const char* capture_key =
      options.capture_header != nullptr && options.capture_header[0] != '\0'
          ? options.capture_header
          : nullptr;
  if (capture_key != nullptr) {
    const char* keys[1] = {capture_key};
    http.collectHeaders(keys, 1);
  }

  if (options.content_type != nullptr && options.content_type[0] != '\0') {
    http.addHeader("Content-Type", options.content_type);
  }
  if (options.header_name != nullptr && options.header_name[0] != '\0') {
    http.addHeader(options.header_name,
                   options.header_value != nullptr ? options.header_value : "");
  }
  if (options.authorization != nullptr && options.authorization[0] != '\0') {
    http.addHeader("Authorization", options.authorization);
  } else if (options.bearer_token != nullptr &&
             options.bearer_token[0] != '\0') {
    String bearer = "Bearer ";
    bearer += options.bearer_token;
    http.addHeader("Authorization", bearer);
  } else if (options.username != nullptr && options.username[0] != '\0') {
    http.setAuthorization(options.username,
                          options.password != nullptr ? options.password : "");
  }

  int status = 0;
  if (post) {
    status = http.POST(
        reinterpret_cast<uint8_t*>(const_cast<char*>(options.body)),
        options.body_len);
  } else {
    status = http.GET();
  }
  out.status = status;

  if (captured_header != nullptr && capture_cap > 0 &&
      capture_key != nullptr) {
    const String value = http.header(capture_key);
    if (value.length() > 0) {
      std::snprintf(captured_header, capture_cap, "%s", value.c_str());
    }
  }

  if (status <= 0) {
    char tls_error[96] = {};
    if (url.startsWith("https://")) {
      secure.lastError(tls_error, sizeof(tls_error));
    }
    LOGW("http: %s %s -> %d (%s) tls=%s", method,
         redact_url(url).c_str(), status,
         HTTPClient::errorToString(status).c_str(), tls_error);
    http.end();
    stream_client->stop();
    return false;
  }

  const int announced = http.getSize();
  const size_t limit = options.max_body != 0 ? options.max_body : 16384;
  LimitedBodyStream sink(limit);
  const int written = http.writeToStream(&sink);
  const bool complete =
      written >= 0 && !sink.truncated() &&
      (announced <= 0 ||
       static_cast<size_t>(written) == static_cast<size_t>(announced));
  out.body = sink.take_body();
  const bool truncated = sink.truncated();
  if (!complete) {
    LOGW("http: %s status=%d read=%d expected=%d got=%u%s",
         redact_url(url).c_str(), status, written, announced,
         static_cast<unsigned>(out.body.length()),
         truncated ? " (truncated)" : "");
  }
  http.end();
  stream_client->stop();
  watchdog_kick(WatchdogTask::NetPoll);
  delay(40);
  return complete;
}

bool http_get(const String& url, size_t max_body, HttpResponse& out) {
  HttpRequestOptions options;
  options.max_body = max_body != 0 ? max_body : 16384;
  return http_request(url, options, out);
}

}  // namespace tablo
