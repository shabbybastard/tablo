#pragma once

#include <cstdint>

#include "core/date_format.h"
#include "core/schedule.h"

namespace tablo {

struct Settings {
  char wifi_ssid[33] = "";
  char wifi_password[65] = "";

  char admin_user[32] = "admin";
  char admin_password[64] = "change-me";

  char timezone[48] = "MSK-3";
  char weather_lat[16] = "";
  char weather_lon[16] = "";

  char ping_gw[64] = "";
  char ping_vps[64] = "";
  char ping_dns[64] = "";

  char ota_manifest_url[192] = "https://shabbybastard.github.io/tablo/manifest.json";
  char note[96] = "Все системы в норме";

  uint8_t brightness = 80;
  bool night_mode = false;
  bool auto_ota = true;
  NightSchedule schedule;
  DateFormat date_format = DateFormat::DayMonthWeekday;
  bool weather_enabled = true;

  /* Xiaomi air purifier (miIO). Appended after the version-2 settings layout;
   * keep new fields at the end so the NVS migration can read old blobs. */
  bool purifier_enabled = false;
  char purifier_ip[16] = "";
  char purifier_token[33] = "";

  /* Home-screen behaviour and external data sources (settings blob v4). */
  bool rotation_enabled = true;
  uint16_t rotation_interval_s = 30;
  uint16_t purifier_interval_s = 300;

  bool docker_enabled = false;
  char docker_url[128] = "";
  char docker_token[64] = "";
  uint16_t docker_interval_s = 60;

  bool transmission_enabled = false;
  char transmission_url[128] = "";
  char transmission_user[32] = "";
  char transmission_password[64] = "";
  uint16_t transmission_interval_s = 15;

  bool opencode_enabled = false;
  char opencode_url[128] = "";
  char opencode_token[64] = "";
  uint16_t opencode_interval_s = 60;

  /* Docker dashboard selection. */
  uint8_t docker_selected_count = 0;
  char docker_selected[5][32] = {};

  /* Per-mode backlight percentages (0..100 logical scale). */
  uint8_t evening_brightness = 48;
  uint8_t night_brightness = 20;

  /* Internal migration marker: 2 means brightness uses the 0..100 scale. */
  uint8_t brightness_scale = 2;
};

/** Defaults built from include/secrets.h when present, otherwise placeholders. */
Settings default_settings();

class ISettingsStore {
 public:
  virtual ~ISettingsStore() = default;
  virtual Settings get() const = 0;
  virtual void save(const Settings& settings) = 0;
};

}  // namespace tablo
