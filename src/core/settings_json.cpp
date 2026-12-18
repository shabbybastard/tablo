#include "settings_json.h"

#include <cctype>
#include <cerrno>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>

#include "core/app_state.h"
#include "core/json.h"
#include "core/miio.h"
#include "core/settings_validate.h"

namespace tablo {
namespace {

constexpr const char kExampleJson[] = R"json({
  "_instructions": "Заполните поля и сохраните файл как tablo-config.json. После импорта удалите пароли с карты.",
  "config_version": 1,
  "wifi_ssid": "",
  "wifi_password": "",
  "admin_user": "",
  "admin_password": "",
  "timezone": "MSK-3",
  "weather_lat": "",
  "weather_lon": "",
  "ping_gw": "",
  "ping_vps": "",
  "ping_dns": "",
  "ota_manifest_url": "https://shabbybastard.github.io/tablo/manifest.json",
  "note": "",
  "purifier_enabled": false,
  "purifier_ip": "",
  "purifier_token": "",
  "purifier_interval_s": 300,
  "rotation_enabled": true,
  "rotation_interval_s": 30,
  "note_enabled": true,
  "docker_enabled": false,
  "docker_url": "",
  "docker_token": "",
  "docker_interval_s": 60,
  "docker_selected": "",
  "transmission_enabled": false,
  "transmission_url": "",
  "transmission_user": "",
  "transmission_password": "",
  "transmission_interval_s": 15,
  "opencode_enabled": false,
  "opencode_url": "",
  "opencode_token": "",
  "opencode_interval_s": 60,
  "brightness": 80,
  "evening_brightness": 48,
  "night_brightness": 20,
  "backlight_pwm_hz": 1000,
  "backlight_min_duty": 14,
  "night_mode": false,
  "auto_ota": true,
  "weather_enabled": true,
  "date_format": 0,
  "night_schedule_enabled": false,
  "evening_start": "18:00",
  "night_start": "23:00",
  "day_start": "07:00"
}
)json";

void set_error(char* error, size_t cap, const char* text) {
  if (error == nullptr || cap == 0) {
    return;
  }
  std::snprintf(error, cap, "%s", text != nullptr ? text : "");
}

void set_field_error(char* error, size_t cap, const char* field, const char* text) {
  if (error == nullptr || cap == 0) {
    return;
  }
  std::snprintf(error, cap, "%s: %s", field, text);
}

bool has_control_chars(const char* text) {
  if (text == nullptr) {
    return false;
  }
  for (const unsigned char* p = reinterpret_cast<const unsigned char*>(text); *p != '\0';
       ++p) {
    if (*p < 0x20 || *p == 0x7F) {
      return true;
    }
  }
  return false;
}

bool read_string_field(JsonDoc& doc, const char* key, char* dst, size_t cap,
                       char* error, size_t error_cap) {
  if (!doc.has(key)) {
    return true;
  }
  const int length = doc.get_string_length(key);
  if (length < 0) {
    set_field_error(error, error_cap, key, "ожидается строка");
    return false;
  }
  if (static_cast<size_t>(length) >= cap) {
    char text[64];
    std::snprintf(text, sizeof(text), "слишком длинное значение (макс. %u)",
                  static_cast<unsigned>(cap - 1));
    set_field_error(error, error_cap, key, text);
    return false;
  }
  if (!doc.get_string(key, dst, cap)) {
    set_field_error(error, error_cap, key, "не удалось прочитать строку");
    return false;
  }
  if (std::strlen(dst) != static_cast<size_t>(length) || has_control_chars(dst)) {
    set_field_error(error, error_cap, key, "управляющие символы запрещены");
    return false;
  }
  return true;
}

bool read_bool_field(JsonDoc& doc, const char* key, bool& value, char* error,
                     size_t error_cap) {
  if (!doc.has(key)) {
    return true;
  }
  if (!doc.get_bool(key, value)) {
    set_field_error(error, error_cap, key, "ожидается true или false");
    return false;
  }
  return true;
}

bool read_int_field(JsonDoc& doc, const char* key, long& value, char* error,
                    size_t error_cap, bool exact = false) {
  if (!doc.has(key)) {
    return true;
  }
  const bool ok = exact ? doc.get_int_exact(key, value) : doc.get_int(key, value);
  if (!ok) {
    set_field_error(error, error_cap, key, "ожидается целое число");
    return false;
  }
  return true;
}

bool starts_with(const char* text, const char* prefix) {
  return text != nullptr && std::strncmp(text, prefix, std::strlen(prefix)) == 0;
}

bool parse_coordinate(const char* text, double min, double max) {
  if (text == nullptr || text[0] == '\0') {
    return false;
  }
  errno = 0;
  char* end = nullptr;
  const double value = std::strtod(text, &end);
  return errno != ERANGE && end != text && *end == '\0' && std::isfinite(value) &&
         value >= min && value <= max;
}

}  // namespace

const char* settings_example_json() { return kExampleJson; }

void format_docker_selection(const Settings& settings, char* out, size_t cap) {
  if (out == nullptr || cap == 0) return;
  out[0] = '\0';
  size_t used = 0;
  const uint8_t count = settings.docker_selected_count < kMaxDockerSelected
                            ? settings.docker_selected_count
                            : static_cast<uint8_t>(kMaxDockerSelected);
  for (uint8_t i = 0; i < count; ++i) {
    const char* name = docker_selected_at(settings, i);
    if (name[0] == '\0') continue;
    const int written = std::snprintf(
        out + used, cap - used, used == 0 ? "%s" : ", %s", name);
    if (written < 0 || static_cast<size_t>(written) >= cap - used) {
      out[cap - 1] = '\0';
      return;
    }
    used += static_cast<size_t>(written);
  }
}

bool parse_docker_selection(const char* text, Settings& settings, char* error,
                            size_t error_cap) {
  settings.docker_selected_count = 0;
  for (size_t i = 0; i < kMaxDockerSelected; ++i) {
    char* slot = docker_selected_at(settings, i);
    if (slot != nullptr) slot[0] = '\0';
  }
  if (text == nullptr) return true;

  const char* p = text;
  while (*p != '\0') {
    while (*p == ' ' || *p == '\t' || *p == ',') ++p;
    if (*p == '\0') break;
    const char* start = p;
    while (*p != '\0' && *p != ',') ++p;
    const char* end = p;
    while (end > start && (end[-1] == ' ' || end[-1] == '\t')) --end;
    const size_t length = static_cast<size_t>(end - start);
    if (length == 0) continue;
    if (length >= sizeof(settings.docker_selected[0])) {
      set_field_error(error, error_cap, "docker_selected",
                      "имя контейнера слишком длинное");
      return false;
    }
    bool duplicate = false;
    for (uint8_t i = 0; i < settings.docker_selected_count; ++i) {
      const char* existing = docker_selected_at(settings, i);
      if (std::strlen(existing) == length &&
          std::memcmp(existing, start, length) == 0) {
        duplicate = true;
        break;
      }
    }
    if (duplicate) continue;
    if (settings.docker_selected_count >= kMaxDockerSelected) {
      char message[96];
      std::snprintf(message, sizeof(message),
                    "можно выбрать не более %u контейнеров",
                    static_cast<unsigned>(kMaxDockerSelected));
      set_field_error(error, error_cap, "docker_selected", message);
      return false;
    }
    char* dst = docker_selected_at(settings, settings.docker_selected_count++);
    if (dst == nullptr) {
      set_field_error(error, error_cap, "docker_selected",
                      "слишком много контейнеров");
      return false;
    }
    std::memcpy(dst, start, length);
    dst[length] = '\0';
  }
  return true;
}

uint32_t settings_config_hash(const char* data, size_t len) {
  uint32_t hash = 2166136261u;
  if (data == nullptr) {
    return hash;
  }
  for (size_t i = 0; i < len; ++i) {
    hash ^= static_cast<unsigned char>(data[i]);
    hash *= 16777619u;
  }
  return hash;
}

bool parse_settings_json(const char* json, size_t len, Settings& out, char* error,
                         size_t error_cap, const Settings* current) {
  if (error != nullptr && error_cap > 0) {
    error[0] = '\0';
  }
  if (json == nullptr || len == 0) {
    set_error(error, error_cap, "Файл пустой");
    return false;
  }
  if (len > kSettingsJsonMaxBytes) {
    set_error(error, error_cap, "Файл слишком большой (максимум 8 КиБ)");
    return false;
  }

  /* Editors on Windows may add a UTF-8 BOM. jsmn does not accept it. */
  const char* text = json;
  size_t text_len = len;
  if (text_len >= 3 && static_cast<unsigned char>(text[0]) == 0xEF &&
      static_cast<unsigned char>(text[1]) == 0xBB &&
      static_cast<unsigned char>(text[2]) == 0xBF) {
    text += 3;
    text_len -= 3;
  }

  JsonDoc doc;
  if (!doc.parse(text, text_len)) {
    set_error(error, error_cap, "Файл не является корректным JSON");
    return false;
  }
  if (!doc.has("config_version") && !doc.has("wifi_ssid") &&
      !doc.has("admin_user") && !doc.has("brightness") &&
      !doc.has("timezone") && !doc.has("note") && !doc.has("docker_url") &&
      !doc.has("purifier_ip") && !doc.has("transmission_url") &&
      !doc.has("opencode_url")) {
    set_error(error, error_cap, "Пустой конфиг: нет ни одного поля");
    return false;
  }

  if (doc.has("config_version")) {
    long version = 0;
    if (!doc.get_int_exact("config_version", version) || version != 1) {
      set_error(error, error_cap, "config_version: поддерживается только версия 1");
      return false;
    }
  }

  Settings settings = default_settings();

  struct StringField {
    const char* key;
    char* dst;
    size_t cap;
  };
  char docker_selected_text[224] = {};
  const StringField fields[] = {
      {"wifi_ssid", settings.wifi_ssid, sizeof(settings.wifi_ssid)},
      {"wifi_password", settings.wifi_password, sizeof(settings.wifi_password)},
      {"admin_user", settings.admin_user, sizeof(settings.admin_user)},
      {"admin_password", settings.admin_password, sizeof(settings.admin_password)},
      {"timezone", settings.timezone, sizeof(settings.timezone)},
      {"weather_lat", settings.weather_lat, sizeof(settings.weather_lat)},
      {"weather_lon", settings.weather_lon, sizeof(settings.weather_lon)},
      {"ping_gw", settings.ping_gw, sizeof(settings.ping_gw)},
      {"ping_vps", settings.ping_vps, sizeof(settings.ping_vps)},
      {"ping_dns", settings.ping_dns, sizeof(settings.ping_dns)},
      {"ota_manifest_url", settings.ota_manifest_url,
       sizeof(settings.ota_manifest_url)},
      {"note", settings.note, sizeof(settings.note)},
      {"purifier_ip", settings.purifier_ip, sizeof(settings.purifier_ip)},
      {"purifier_token", settings.purifier_token,
       sizeof(settings.purifier_token)},
      {"docker_url", settings.docker_url, sizeof(settings.docker_url)},
      {"docker_token", settings.docker_token, sizeof(settings.docker_token)},
      {"docker_selected", docker_selected_text, sizeof(docker_selected_text)},
      {"transmission_url", settings.transmission_url,
       sizeof(settings.transmission_url)},
      {"transmission_user", settings.transmission_user,
       sizeof(settings.transmission_user)},
      {"transmission_password", settings.transmission_password,
       sizeof(settings.transmission_password)},
      {"opencode_url", settings.opencode_url,
       sizeof(settings.opencode_url)},
      {"opencode_token", settings.opencode_token,
       sizeof(settings.opencode_token)},
  };
  for (const StringField& field : fields) {
    if (!read_string_field(doc, field.key, field.dst, field.cap, error, error_cap)) {
      return false;
    }
  }
  if (!parse_docker_selection(docker_selected_text, settings, error,
                              error_cap)) {
    return false;
  }

  long number = 0;
  if (doc.has("brightness")) {
    if (!read_int_field(doc, "brightness", number, error, error_cap, true)) {
      return false;
    }
    if (number < 0 || number > 100) {
      set_field_error(error, error_cap, "brightness", "допустимо 0..100");
      return false;
    }
    settings.brightness = static_cast<uint8_t>(number);
  }

  const struct BrightnessField {
    const char* key;
    uint8_t* dst;
  } brightness_fields[] = {
      {"evening_brightness", &settings.evening_brightness},
      {"night_brightness", &settings.night_brightness},
  };
  for (const BrightnessField& field : brightness_fields) {
    if (!doc.has(field.key)) continue;
    if (!read_int_field(doc, field.key, number, error, error_cap, true)) {
      return false;
    }
    if (number < 0 || number > 100) {
      set_field_error(error, error_cap, field.key, "допустимо 0..100");
      return false;
    }
    *field.dst = static_cast<uint8_t>(number);
  }

  if (doc.has("backlight_pwm_hz")) {
    if (!read_int_field(doc, "backlight_pwm_hz", number, error, error_cap,
                        true)) {
      return false;
    }
    if (number < 100 || number > 20000) {
      set_field_error(error, error_cap, "backlight_pwm_hz",
                      "допустимо 100..20000 Гц");
      return false;
    }
    settings.backlight_pwm_hz = static_cast<uint16_t>(number);
  }
  if (doc.has("backlight_min_duty")) {
    if (!read_int_field(doc, "backlight_min_duty", number, error, error_cap,
                        true)) {
      return false;
    }
    if (number < 1 || number > 100) {
      set_field_error(error, error_cap, "backlight_min_duty",
                      "допустимо 1..100%");
      return false;
    }
    settings.backlight_min_duty = static_cast<uint8_t>(number);
  }
  if (!read_bool_field(doc, "night_mode", settings.night_mode, error, error_cap)) {
    return false;
  }
  if (!read_bool_field(doc, "auto_ota", settings.auto_ota, error, error_cap)) {
    return false;
  }
  if (!read_bool_field(doc, "weather_enabled", settings.weather_enabled, error,
                       error_cap)) {
    return false;
  }
  if (!read_bool_field(doc, "purifier_enabled", settings.purifier_enabled, error,
                       error_cap)) {
    return false;
  }
  if (!read_bool_field(doc, "rotation_enabled", settings.rotation_enabled, error,
                       error_cap) ||
      !read_bool_field(doc, "docker_enabled", settings.docker_enabled, error,
                       error_cap) ||
      !read_bool_field(doc, "transmission_enabled",
                       settings.transmission_enabled, error, error_cap) ||
      !read_bool_field(doc, "opencode_enabled", settings.opencode_enabled,
                       error, error_cap)) {
    return false;
  }

  const struct IntervalField {
    const char* key;
    uint16_t* dst;
  } interval_fields[] = {
      {"rotation_interval_s", &settings.rotation_interval_s},
      {"purifier_interval_s", &settings.purifier_interval_s},
      {"docker_interval_s", &settings.docker_interval_s},
      {"transmission_interval_s", &settings.transmission_interval_s},
      {"opencode_interval_s", &settings.opencode_interval_s},
  };
  for (const IntervalField& field : interval_fields) {
    if (!doc.has(field.key)) continue;
    long value = 0;
    if (!read_int_field(doc, field.key, value, error, error_cap, true) ||
        value < 1 || value > 3600) {
      set_field_error(error, error_cap, field.key,
                      "ожидается целое число 1..3600");
      return false;
    }
    *field.dst = static_cast<uint16_t>(value);
  }

  if (doc.has("date_format")) {
    if (!read_int_field(doc, "date_format", number, error, error_cap, true)) {
      return false;
    }
    if (number < 0 || number > 2) {
      set_field_error(error, error_cap, "date_format", "допустимо 0..2");
      return false;
    }
    settings.date_format = static_cast<DateFormat>(number);
  }
  if (!read_bool_field(doc, "note_enabled", settings.note_enabled, error,
                       error_cap)) {
    return false;
  }
  if (!read_bool_field(doc, "night_schedule_enabled", settings.schedule.enabled,
                       error, error_cap)) {
    return false;
  }

  bool schedule_time_present = false;
  const struct TimeField {
    const char* key;
    uint16_t* dst;
  } time_fields[] = {
      {"evening_start", &settings.schedule.evening_min},
      {"night_start", &settings.schedule.night_min},
      {"day_start", &settings.schedule.day_min},
  };
  for (const TimeField& field : time_fields) {
    if (!doc.has(field.key)) {
      continue;
    }
    schedule_time_present = true;
    const int length = doc.get_string_length(field.key);
    char text[12] = {};
    if (length < 0 || static_cast<size_t>(length) >= sizeof(text) ||
        !doc.get_string(field.key, text, sizeof(text)) ||
        !parse_hhmm(text, *field.dst)) {
      set_field_error(error, error_cap, field.key, "ожидается время HH:MM");
      return false;
    }
  }
  if ((settings.schedule.enabled || schedule_time_present) &&
      !night_schedule_valid(settings.schedule)) {
    set_error(error, error_cap,
              "Расписание: день, вечер и ночь должны идти по возрастанию");
    return false;
  }

  if (current != nullptr) {
    const bool has_purifier_token = doc.has("purifier_token");
    const bool has_docker_token = doc.has("docker_token");
    const bool has_transmission_password = doc.has("transmission_password");
    const bool has_opencode_token = doc.has("opencode_token");
    // A present but empty secret keeps the saved value; an absent key still
    // follows the normal "missing = default" rule.
    if (has_purifier_token && settings.purifier_token[0] == '\0') {
      std::snprintf(settings.purifier_token,
                    sizeof(settings.purifier_token), "%s",
                    current->purifier_token);
    }
    if (has_docker_token && settings.docker_token[0] == '\0') {
      std::snprintf(settings.docker_token, sizeof(settings.docker_token), "%s",
                    current->docker_token);
    }
    if (has_transmission_password &&
        settings.transmission_password[0] == '\0') {
      std::snprintf(settings.transmission_password,
                    sizeof(settings.transmission_password), "%s",
                    current->transmission_password);
    }
    if (has_opencode_token && settings.opencode_token[0] == '\0') {
      std::snprintf(settings.opencode_token,
                    sizeof(settings.opencode_token), "%s",
                    current->opencode_token);
    }
  }

  if (settings.wifi_ssid[0] == '\0') {
    set_field_error(error, error_cap, "wifi_ssid", "обязательное поле");
    return false;
  }
  if (settings.admin_user[0] == '\0') {
    set_field_error(error, error_cap, "admin_user", "обязательное поле");
    return false;
  }
  if (std::strchr(settings.admin_user, ':') != nullptr) {
    set_field_error(error, error_cap, "admin_user",
                    "имя не должно содержать ':'");
    return false;
  }
  if (std::strlen(settings.admin_password) < 8 ||
      std::strcmp(settings.admin_password, "change-me") == 0) {
    set_field_error(error, error_cap, "admin_password",
                    "минимум 8 символов, не change-me");
    return false;
  }

  const bool lat_empty = settings.weather_lat[0] == '\0';
  const bool lon_empty = settings.weather_lon[0] == '\0';
  if (lat_empty != lon_empty) {
    set_error(error, error_cap,
              "weather_lat и weather_lon должны быть заполнены вместе");
    return false;
  }
  if (!lat_empty && !parse_coordinate(settings.weather_lat, -90.0, 90.0)) {
    set_field_error(error, error_cap, "weather_lat", "ожидается число от -90 до 90");
    return false;
  }
  if (!lon_empty && !parse_coordinate(settings.weather_lon, -180.0, 180.0)) {
    set_field_error(error, error_cap, "weather_lon", "ожидается число от -180 до 180");
    return false;
  }

  if (settings.ota_manifest_url[0] != '\0' &&
      !starts_with(settings.ota_manifest_url, "https://")) {
    set_field_error(error, error_cap, "ota_manifest_url", "разрешён только https://");
    return false;
  }

  uint8_t token[kMiioTokenBytes] = {};
  if (settings.purifier_ip[0] != '\0' &&
      !miio_valid_ipv4(settings.purifier_ip)) {
    set_field_error(error, error_cap, "purifier_ip",
                    "ожидается IPv4-адрес");
    return false;
  }
  if (settings.purifier_token[0] != '\0' &&
      !miio_parse_token(settings.purifier_token, token)) {
    set_field_error(error, error_cap, "purifier_token",
                    "нужно 32 hex-символа");
    return false;
  }
  if (settings.purifier_enabled &&
      (settings.purifier_ip[0] == '\0' ||
       settings.purifier_token[0] == '\0')) {
    set_error(error, error_cap,
              "Очиститель: укажите IP и токен или выключите опрос");
    return false;
  }
  if (!settings_validate_external(settings, error, error_cap)) {
    return false;
  }
  settings_sanitize(settings);

  out = settings;
  return true;
}

}  // namespace tablo
