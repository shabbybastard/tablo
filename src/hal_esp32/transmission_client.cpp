#include "transmission_client.h"

#include <Arduino.h>

#include <cstdio>
#include <cstring>

#include "core/transmission.h"
#include "http_client.h"

namespace tablo {
namespace {

constexpr size_t kMaxBody = 24576;
constexpr uint16_t kConnectTimeoutMs = 4000;
constexpr uint16_t kReadTimeoutMs = 6000;

void set_error(char* error, size_t cap, const char* text) {
  if (error == nullptr || cap == 0) return;
  std::snprintf(error, cap, "%s", text != nullptr ? text : "");
}

void set_http_error(int status, char* error, size_t cap) {
  if (status == 401 || status == 403) {
    set_error(error, cap, "Ошибка авторизации");
  } else {
    char text[24] = {};
    std::snprintf(text, sizeof(text), "HTTP %d", status);
    set_error(error, cap, text);
  }
}

bool usable_url(const char* url) {
  return url != nullptr &&
         (std::strncmp(url, "http://", 7) == 0 ||
          std::strncmp(url, "https://", 8) == 0);
}

String rpc_url(const char* base_url) {
  String url(base_url);
  while (url.endsWith("/")) {
    url.remove(url.length() - 1);
  }
  if (!url.endsWith("/transmission/rpc")) {
    url += "/transmission/rpc";
  }
  return url;
}

}  // namespace

void TransmissionClient::reset() { session_id_[0] = '\0'; }

bool TransmissionClient::poll(const char* base_url, const char* user,
                              const char* password, TransmissionInfo& info,
                              char* error, size_t error_cap) {
  set_error(error, error_cap, "");
  if (!usable_url(base_url)) {
    set_error(error, error_cap, "Неверный URL");
    return false;
  }

  const String url = rpc_url(base_url);
  if (std::strncmp(url.c_str(), url_, sizeof(url_)) != 0) {
    std::snprintf(url_, sizeof(url_), "%s", url.c_str());
    session_id_[0] = '\0';
  }

  auto rpc = [&](const char* body, HttpResponse& response) -> bool {
    HttpRequestOptions options;
    options.method = "POST";
    options.body = body;
    options.body_len = std::strlen(body);
    options.content_type = "application/json";
    options.username = user != nullptr && user[0] != '\0' ? user : nullptr;
    options.password = password != nullptr ? password : "";
    options.capture_header = "X-Transmission-Session-Id";
    options.connect_timeout_ms = kConnectTimeoutMs;
    options.read_timeout_ms = kReadTimeoutMs;
    options.max_body = kMaxBody;
    if (session_id_[0] != '\0') {
      options.header_name = "X-Transmission-Session-Id";
      options.header_value = session_id_;
    }

    char captured[64] = {};
    bool ok = http_request(url, options, response, captured, sizeof(captured));
    if (response.status == 409) {
      if (captured[0] == '\0') {
        set_error(error, error_cap, "Ошибка сессии");
        return false;
      }
      std::snprintf(session_id_, sizeof(session_id_), "%s", captured);
      options.header_name = "X-Transmission-Session-Id";
      options.header_value = session_id_;
      ok = http_request(url, options, response, captured, sizeof(captured));
      if (response.status == 409) {
        set_error(error, error_cap, "Ошибка сессии");
        return false;
      }
    }
    if (!ok) {
      set_error(error, error_cap, "Нет связи");
      return false;
    }
    if (response.status != 200) {
      set_http_error(response.status, error, error_cap);
      return false;
    }
    set_error(error, error_cap, "");
    return true;
  };

  char stats_request[96] = {};
  if (transmission_build_stats_request(stats_request, sizeof(stats_request)) ==
      0) {
    set_error(error, error_cap, "Ошибка запроса");
    return false;
  }
  HttpResponse response;
  if (!rpc(stats_request, response)) return false;
  if (!transmission_parse_session_stats(response.body.c_str(),
                                        response.body.length(), info)) {
    set_error(error, error_cap, "Ошибка ответа");
    return false;
  }

  char torrent_request[512] = {};
  if (transmission_build_torrent_request(torrent_request,
                                         sizeof(torrent_request)) == 0) {
    set_error(error, error_cap, "Ошибка запроса");
    return false;
  }

  /* Speed/queue counters are the primary data. A torrent-get failure must not
   * hide a working Transmission, so it only clears the torrent row when the
   * server answered but had no recently active torrents. */
  HttpResponse torrent_response;
  if (rpc(torrent_request, torrent_response)) {
    if (!transmission_parse_torrents(torrent_response.body.c_str(),
                                     torrent_response.body.length(), info)) {
      info.torrent_valid = false;
      info.torrent_name[0] = '\0';
      info.downloaded_bytes = 0;
      info.total_bytes = 0;
      info.progress_pct = 0;
    }
  }
  set_error(error, error_cap, "");

  info.online = true;
  info.updated_uptime_s = millis() / 1000U;
  std::snprintf(info.status, sizeof(info.status), "Подключено");
  return true;
}

}  // namespace tablo
