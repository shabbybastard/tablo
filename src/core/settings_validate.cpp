#include "settings_validate.h"

#include "core/app_state.h"

#include <cctype>
#include <cstdio>
#include <cstring>

namespace tablo {
namespace {

bool starts_with(const char* text, const char* prefix) {
  return text != nullptr &&
         std::strncmp(text, prefix, std::strlen(prefix)) == 0;
}

void set_error(char* error, size_t cap, const char* text) {
  if (error == nullptr || cap == 0) return;
  std::snprintf(error, cap, "%s", text != nullptr ? text : "");
}

}  // namespace

bool settings_need_setup(const Settings& settings) {
  return settings.wifi_ssid[0] == '\0' || settings.admin_user[0] == '\0' ||
         settings.admin_password[0] == '\0' ||
         std::strlen(settings.admin_password) < 8 ||
         std::strcmp(settings.admin_password, "change-me") == 0;
}

bool settings_valid_url(const char* url) {
  if (url == nullptr || url[0] == '\0') return false;
  const char* authority = nullptr;
  if (starts_with(url, "http://")) {
    authority = url + 7;
  } else if (starts_with(url, "https://")) {
    authority = url + 8;
  } else {
    return false;
  }
  if (*authority == '\0' || *authority == '/' || *authority == '?' ||
      *authority == '#') {
    return false;
  }
  for (const unsigned char* p = reinterpret_cast<const unsigned char*>(url);
       *p != '\0'; ++p) {
    if (*p <= 0x20 || *p == 0x7F) return false;
  }
  const char* end = std::strpbrk(authority, "/?#");
  const char* authority_end =
      end != nullptr ? end : authority + std::strlen(authority);
  if (authority_end == authority) return false;

  // Userinfo in URLs is rejected: credentials must use the dedicated fields,
  // otherwise they would be displayed on the device and stored in NVS/JSON.
  for (const char* p = authority; p < authority_end; ++p) {
    if (*p == '@') return false;
  }
  if (*authority == '\0' || *authority == ':') return false;
  return true;
}

namespace {

bool is_secret_query_key(const char* key, size_t len) {
  static const char* const names[] = {
      "token", "key", "password", "pass", "secret", "session",
      "auth",  "apikey", "access_token", "api_key",
  };
  char decoded[32] = {};
  size_t out = 0;
  for (size_t i = 0; i < len && out + 1 < sizeof(decoded); ++i) {
    char c = key[i];
    if (c == '%' && i + 2 < len) {
      const auto hex = [](char v) -> int {
        if (v >= '0' && v <= '9') return v - '0';
        if (v >= 'a' && v <= 'f') return v - 'a' + 10;
        if (v >= 'A' && v <= 'F') return v - 'A' + 10;
        return -1;
      };
      const int hi = hex(key[i + 1]);
      const int lo = hex(key[i + 2]);
      if (hi >= 0 && lo >= 0) {
        decoded[out++] = static_cast<char>((hi << 4) | lo);
        i += 2;
        continue;
      }
    }
    decoded[out++] = c;
  }
  decoded[out] = '\0';
  for (const char* name : names) {
    if (std::strlen(name) != out) continue;
    bool equal = true;
    for (size_t i = 0; i < out; ++i) {
      const char a = static_cast<char>(
          std::tolower(static_cast<unsigned char>(decoded[i])));
      if (a != name[i]) {
        equal = false;
        break;
      }
    }
    if (equal) return true;
  }
  return false;
}

void redact_query_values(char* text, size_t cap) {
  char* query = std::strchr(text, '?');
  if (query == nullptr) return;
  char rebuilt[256] = {};
  size_t used = static_cast<size_t>(query - text) + 1;
  if (used >= sizeof(rebuilt) || used >= cap) return;
  std::memcpy(rebuilt, text, used);
  const char* p = query + 1;
  while (*p != '\0') {
    const char* amp = std::strchr(p, '&');
    const size_t length = amp != nullptr ? static_cast<size_t>(amp - p)
                                         : std::strlen(p);
    const char* eq = static_cast<const char*>(
        std::memchr(p, '=', length));
    if (eq != nullptr && is_secret_query_key(p, static_cast<size_t>(eq - p))) {
      const char* repl = "***";
      const size_t repl_len = 3;
      if (used + static_cast<size_t>(eq - p) + 1 + repl_len >= sizeof(rebuilt)) {
        break;
      }
      const size_t key_len = static_cast<size_t>(eq - p);
      std::memcpy(rebuilt + used, p, key_len);
      used += key_len;
      rebuilt[used++] = '=';
      std::memcpy(rebuilt + used, repl, repl_len);
      used += repl_len;
    } else {
      if (used + length >= sizeof(rebuilt)) break;
      std::memcpy(rebuilt + used, p, length);
      used += length;
    }
    if (amp == nullptr) break;
    if (used + 1 >= sizeof(rebuilt)) break;
    rebuilt[used++] = '&';
    p = amp + 1;
  }
  rebuilt[used] = '\0';
  std::snprintf(text, cap, "%s", rebuilt);
}

}  // namespace

void redact_url_for_display(const char* url, char* out, size_t cap) {
  if (out == nullptr || cap == 0) return;
  out[0] = '\0';
  if (url == nullptr) return;

  const char* scheme = std::strstr(url, "://");
  const char* authority = scheme != nullptr ? scheme + 3 : url;
  const char* end = std::strpbrk(authority, "/?#");
  const char* at = nullptr;
  for (const char* p = authority; *p != '\0' && (end == nullptr || p < end);
       ++p) {
    if (*p == '@') {
      at = p;
      break;
    }
  }

  if (at == nullptr) {
    std::snprintf(out, cap, "%s", url);
  } else {
    const size_t prefix = static_cast<size_t>(authority - url);
    if (prefix + 3 >= cap) {
      std::snprintf(out, cap, "***");
    } else {
      std::memcpy(out, url, prefix);
      std::memcpy(out + prefix, "***", 3);
      std::snprintf(out + prefix + 3, cap - prefix - 3, "%s", at);
    }
  }
  redact_query_values(out, cap);
}

namespace {

bool ensure_nul_terminated(char* text, size_t cap) {
  if (text == nullptr || cap == 0) return false;
  if (std::memchr(text, '\0', cap) != nullptr) return false;
  text[cap - 1] = '\0';
  return true;
}

bool clamp_u16(uint16_t& value, uint16_t lo, uint16_t hi) {
  if (value < lo) {
    value = lo;
    return true;
  }
  if (value > hi) {
    value = hi;
    return true;
  }
  return false;
}

}  // namespace

bool settings_sanitize(Settings& settings) {
  bool changed = false;

  char* strings[] = {
      settings.wifi_ssid,
      settings.wifi_password,
      settings.admin_user,
      settings.admin_password,
      settings.timezone,
      settings.weather_lat,
      settings.weather_lon,
      settings.ping_gw,
      settings.ping_vps,
      settings.ping_dns,
      settings.ota_manifest_url,
      settings.note,
      settings.purifier_ip,
      settings.purifier_token,
      settings.docker_url,
      settings.docker_token,
      settings.transmission_url,
      settings.transmission_user,
      settings.transmission_password,
      settings.opencode_url,
      settings.opencode_token,
  };
  const size_t caps[] = {
      sizeof(settings.wifi_ssid),
      sizeof(settings.wifi_password),
      sizeof(settings.admin_user),
      sizeof(settings.admin_password),
      sizeof(settings.timezone),
      sizeof(settings.weather_lat),
      sizeof(settings.weather_lon),
      sizeof(settings.ping_gw),
      sizeof(settings.ping_vps),
      sizeof(settings.ping_dns),
      sizeof(settings.ota_manifest_url),
      sizeof(settings.note),
      sizeof(settings.purifier_ip),
      sizeof(settings.purifier_token),
      sizeof(settings.docker_url),
      sizeof(settings.docker_token),
      sizeof(settings.transmission_url),
      sizeof(settings.transmission_user),
      sizeof(settings.transmission_password),
      sizeof(settings.opencode_url),
      sizeof(settings.opencode_token),
  };
  for (size_t i = 0; i < sizeof(strings) / sizeof(strings[0]); ++i) {
    changed = ensure_nul_terminated(strings[i], caps[i]) || changed;
  }
  if (std::strchr(settings.admin_user, ':') != nullptr) {
    settings.admin_user[0] = '\0';
    changed = true;
  }

  if (settings.docker_selected_count > kMaxDockerSelected) {
    settings.docker_selected_count =
        static_cast<uint8_t>(kMaxDockerSelected);
    changed = true;
  }
  for (size_t i = 0; i < kMaxDockerSelected; ++i) {
    char* slot = docker_selected_at(settings, i);
    if (slot == nullptr) continue;
    changed =
        ensure_nul_terminated(slot, sizeof(settings.docker_selected[0])) ||
        changed;
  }

  const auto clamp_percent = [&](uint8_t& value) {
    if (value > 100) {
      value = 100;
      changed = true;
    }
  };
  clamp_percent(settings.brightness);
  clamp_percent(settings.evening_brightness);
  clamp_percent(settings.night_brightness);
  if (settings.backlight_min_duty < 1) {
    settings.backlight_min_duty = 1;
    changed = true;
  } else if (settings.backlight_min_duty > 100) {
    settings.backlight_min_duty = 100;
    changed = true;
  }

  changed = clamp_u16(settings.backlight_pwm_hz, 100, 20000) || changed;
  changed = clamp_u16(settings.rotation_interval_s, 10, 300) || changed;
  changed = clamp_u16(settings.purifier_interval_s, 60, 3600) || changed;
  changed = clamp_u16(settings.docker_interval_s, 30, 3600) || changed;
  changed = clamp_u16(settings.transmission_interval_s, 10, 600) || changed;
  changed = clamp_u16(settings.opencode_interval_s, 30, 3600) || changed;

  if (settings.date_format != DateFormat::WeekdayDayMonth &&
      settings.date_format != DateFormat::DayMonthWeekday &&
      settings.date_format != DateFormat::Numeric) {
    settings.date_format = DateFormat::DayMonthWeekday;
    changed = true;
  }
  if (!night_schedule_valid(settings.schedule)) {
    settings.schedule = NightSchedule{};
    changed = true;
  }
  return changed;
}

bool settings_bool_fields_valid(const Settings& settings) {
  const auto valid = [](const bool& value) {
    unsigned char raw = 0;
    std::memcpy(&raw, &value, sizeof(raw));
    return raw <= 1;
  };
  return valid(settings.night_mode) && valid(settings.auto_ota) &&
         valid(settings.weather_enabled) && valid(settings.purifier_enabled) &&
         valid(settings.rotation_enabled) && valid(settings.docker_enabled) &&
         valid(settings.transmission_enabled) &&
         valid(settings.opencode_enabled) && valid(settings.schedule.enabled) &&
         valid(settings.note_enabled);
}



bool settings_validate_external(const Settings& settings, char* error,
                                size_t error_cap) {
  if (settings.rotation_enabled &&
      (settings.rotation_interval_s < 10 || settings.rotation_interval_s > 300)) {
    set_error(error, error_cap,
              "rotation_interval_s: допустимо 10..300 секунд");
    return false;
  }
  if (settings.purifier_enabled &&
      (settings.purifier_interval_s < 60 ||
       settings.purifier_interval_s > 3600)) {
    set_error(error, error_cap,
              "purifier_interval_s: допустимо 60..3600 секунд");
    return false;
  }

  if (settings.docker_url[0] != '\0' && !settings_valid_url(settings.docker_url)) {
    set_error(error, error_cap,
              "docker_url: ожидается http:// или https:// адрес");
    return false;
  }
  if (settings.docker_enabled && settings.docker_url[0] == '\0') {
    set_error(error, error_cap, "Docker: укажите URL или выключите опрос");
    return false;
  }
  if (settings.docker_enabled &&
      (settings.docker_interval_s < 30 || settings.docker_interval_s > 3600)) {
    set_error(error, error_cap,
              "docker_interval_s: допустимо 30..3600 секунд");
    return false;
  }
  if (settings.docker_selected_count > kMaxDockerSelected) {
    char message[96];
    std::snprintf(message, sizeof(message),
                  "docker_selected: можно выбрать не более %u контейнеров",
                  static_cast<unsigned>(kMaxDockerSelected));
    set_error(error, error_cap, message);
    return false;
  }
  for (uint8_t i = 0; i < settings.docker_selected_count; ++i) {
    const char* name = docker_selected_at(settings, i);
    if (name == nullptr || name[0] == '\0' || std::strlen(name) >= 32) {
      set_error(error, error_cap,
                "docker_selected: имя контейнера пустое или слишком длинное");
      return false;
    }
  }

  if (settings.transmission_url[0] != '\0' &&
      !settings_valid_url(settings.transmission_url)) {
    set_error(error, error_cap,
              "transmission_url: ожидается http:// или https:// адрес");
    return false;
  }
  if (settings.transmission_enabled && settings.transmission_url[0] == '\0') {
    set_error(error, error_cap,
              "Transmission: укажите URL или выключите опрос");
    return false;
  }
  if (settings.transmission_enabled &&
      (settings.transmission_interval_s < 10 ||
       settings.transmission_interval_s > 600)) {
    set_error(error, error_cap,
              "transmission_interval_s: допустимо 10..600 секунд");
    return false;
  }

  if (settings.opencode_url[0] != '\0' &&
      !settings_valid_url(settings.opencode_url)) {
    set_error(error, error_cap,
              "opencode_url: ожидается http:// или https:// адрес");
    return false;
  }
  if (settings.opencode_enabled && settings.opencode_url[0] == '\0') {
    set_error(error, error_cap,
              "OpenCode: укажите URL или выключите опрос");
    return false;
  }
  if (settings.opencode_enabled &&
      (settings.opencode_interval_s < 30 ||
       settings.opencode_interval_s > 3600)) {
    set_error(error, error_cap,
              "opencode_interval_s: допустимо 30..3600 секунд");
    return false;
  }

  return true;
}

}  // namespace tablo
