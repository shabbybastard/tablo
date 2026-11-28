#include "opencode_client.h"

#include <Arduino.h>

#include <cstdio>
#include <cstring>

#include "core/opencode_status.h"
#include "http_client.h"

namespace tablo {
namespace {

constexpr size_t kMaxBody = 8192;

void set_error(char* error, size_t cap, const char* text) {
  if (error == nullptr || cap == 0) return;
  std::snprintf(error, cap, "%s", text != nullptr ? text : "");
}

void set_http_error(int status, char* error, size_t cap) {
  if (status == 401 || status == 403) {
    set_error(error, cap, "Ошибка авторизации");
  } else if (status == 404) {
    set_error(error, cap, "URL не найден");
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

}  // namespace

bool OpenCodeClient::poll(const char* url, const char* token,
                          OpenCodeInfo& info, char* error,
                          size_t error_cap) {
  set_error(error, error_cap, "");
  if (!usable_url(url)) {
    set_error(error, error_cap, "Неверный URL");
    return false;
  }

  HttpRequestOptions options;
  options.max_body = kMaxBody;
  options.connect_timeout_ms = 5000;
  options.read_timeout_ms = 6000;
  options.bearer_token = token;

  HttpResponse response;
  if (!http_request(String(url), options, response)) {
    set_error(error, error_cap, "Нет связи");
    return false;
  }
  if (response.status != 200) {
    set_http_error(response.status, error, error_cap);
    return false;
  }
  if (!opencode_parse_status(response.body.c_str(), response.body.length(),
                             info)) {
    set_error(error, error_cap, "Ошибка ответа");
    return false;
  }

  info.online = true;
  info.updated_uptime_s = millis() / 1000U;
  std::snprintf(info.status, sizeof(info.status), "Подключено");
  return true;
}

}  // namespace tablo
