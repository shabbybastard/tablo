#pragma once

#include <cstddef>
#include <cstdint>

#include "core/date_format.h"
#include "core/schedule.h"

namespace tablo {

constexpr size_t kMaxPingTargets = 3;
constexpr size_t kMaxWifiScan = 12;

struct TimeInfo {
  bool valid = false;
  uint8_t hour = 0;
  uint8_t minute = 0;
  char date_text[32] = "";
};

struct WeatherInfo {
  bool valid = false;
  int16_t temp_c = 0;
  int16_t feels_like_c = 0;
  int16_t humidity = -1;
  int16_t wind_ms = -1;
  int16_t pm25 = -1;
  int16_t aqi = -1;
  int16_t weather_code = -1;
  char condition[24] = "";
  char status[40] = "";
  uint32_t updated_uptime_s = 0;
};

struct PingInfo {
  char label[8] = "";
  bool configured = false;
  bool online = false;
  uint16_t ms = 0;
};

/** Local air purifier data, polled over the miIO protocol. */
struct ExternalInfo {
  bool enabled = false;
  bool configured = false;
  bool valid = false;   // at least one successful poll
  bool online = false;  // the latest poll succeeded
  char ip[16] = "";
  bool token_set = false;
  char model[32] = "";
  char status[48] = "";
  bool power = false;
  bool power_valid = false;
  int16_t mode = -1;
  int16_t fan_level = -1;
  int16_t pm25 = -1;
  int16_t temperature = 0;
  bool temperature_valid = false;
  int16_t humidity = 0;
  bool humidity_valid = false;
  int16_t filter_life = -1;
  int16_t tvoc = -1;
  uint32_t updated_uptime_s = 0;
};

constexpr size_t kMaxDockerContainers = 6;
constexpr size_t kMaxDockerAvailable = 16;
constexpr size_t kMaxDockerSelected = 6;

struct DockerContainer {
  char name[32] = "";
  char state[12] = "";  // "up", "down", "paused"
};

struct DockerInfo {
  bool enabled = false;
  bool configured = false;
  bool valid = false;
  bool online = false;
  char url[128] = "";
  bool token_set = false;
  uint16_t interval_s = 60;
  char status[48] = "";
  uint8_t count = 0;
  uint8_t running = 0;
  uint8_t available_count = 0;
  DockerContainer available[kMaxDockerAvailable];
  uint8_t selected_count = 0;
  char selected[kMaxDockerSelected][32] = {};
  DockerContainer containers[kMaxDockerContainers];
  bool resources_valid = false;
  uint16_t cpu_pct = 0;
  uint8_t ram_pct = 0;
  uint32_t updated_uptime_s = 0;
};

struct TransmissionInfo {
  bool enabled = false;
  bool configured = false;
  bool valid = false;
  bool online = false;
  char url[128] = "";
  char user[32] = "";
  bool password_set = false;
  uint16_t interval_s = 15;
  char status[48] = "";
  uint32_t down_bps = 0;
  uint32_t up_bps = 0;
  uint16_t active = 0;
  uint16_t queued = 0;
  uint64_t downloaded_bytes = 0;
  uint64_t total_bytes = 0;
  char torrent_name[64] = "";
  uint8_t progress_pct = 0;
  bool torrent_valid = false;
  uint32_t updated_uptime_s = 0;
};

constexpr size_t kOpenCodeComponentCount = 2;
constexpr size_t kOpenCodeUsageMeterCount = 3;

/** Remaining allowance meter shown on the OpenCode status card. */
struct OpenCodeUsageMeter {
  uint8_t remaining_pct = 0;
  bool valid = false;
};

/** Per-service status shown on the OpenCode status card. */
struct OpenCodeInfo {
  bool enabled = false;
  bool configured = false;
  bool valid = false;
  bool online = false;
  char url[128] = "";
  bool token_set = false;
  uint16_t interval_s = 60;
  char status[48] = "";
  char overall[16] = "";  // operational / degraded / outage / unknown
  bool stale = false;
  bool peak = false;  // upstream reports weekday peak-hours pricing
  // inference, go in that order.
  char components[kOpenCodeComponentCount][16] = {};
  // rolling (5h), weekly, monthly in that order.
  OpenCodeUsageMeter usage[kOpenCodeUsageMeterCount];
  uint32_t updated_uptime_s = 0;
};

struct OtaInfo {
  bool available = false;
  bool downloading = false;
  bool checked = false;
  bool error = false;
  int progress = 0;
  char version[24] = "";
  char status[48] = "";
};

enum class SetupMode : uint8_t {
  None = 0,
  Choice,
  Wifi,
  Sd,
};

struct SetupInfo {
  bool active = false;
  SetupMode mode = SetupMode::None;
  bool card_present = false;
  bool card_mounted = false;
  char status[192] = "";
  char hint[192] = "";
  char ap_ssid[24] = "";
  char ap_password[40] = "";
};

struct SdImportInfo {
  bool pending = false;
  bool invalid = false;
  bool applying = false;
  uint32_t event_id = 0;
  char file[48] = "";
  char error[192] = "";
};

struct WifiScanEntry {
  char ssid[33] = "";
  int8_t rssi = 0;
  bool secure = false;
};

struct WifiScanInfo {
  bool scanning = false;
  uint8_t count = 0;
  uint32_t generation = 0;
  WifiScanEntry entries[kMaxWifiScan];
};

struct AppState {
  TimeInfo time;
  WeatherInfo weather;
  ExternalInfo external;
  DockerInfo docker;
  TransmissionInfo transmission;
  OpenCodeInfo opencode;
  PingInfo pings[kMaxPingTargets];
  OtaInfo ota;
  bool wifi_connected = false;
  int8_t wifi_rssi = 0;
  char ip[16] = "";
  uint8_t brightness = 80;
  uint8_t evening_brightness = 48;
  uint8_t night_brightness = 20;
  uint16_t backlight_pwm_hz = 1000;
  uint8_t backlight_min_duty = 14;
  bool night_mode = false;
  DisplayMode display_mode = DisplayMode::Day;
  NightSchedule schedule;
  DateFormat date_format = DateFormat::DayMonthWeekday;
  bool weather_enabled = true;
  char timezone[48] = "MSK-3";
  WifiScanInfo wifi_scan;
  char wifi_ssid[33] = "";
  char wifi_status[64] = "";
  char fw_version[24] = "";
  char note[96] = "";
  uint32_t uptime_s = 0;
  uint16_t cpu_mhz = 0;
  uint32_t flash_used = 0;
  uint32_t flash_total = 0;
  uint32_t ram_free = 0;
  uint32_t ram_total = 0;
  bool rotation_enabled = true;
  uint16_t rotation_interval_s = 30;
  bool note_enabled = true;
  uint16_t purifier_interval_s = 300;
  uint32_t revision = 0;
  SetupInfo setup;
  SdImportInfo sd_import;
};

constexpr size_t kPingGateway = 0;
constexpr size_t kPingVps = 1;
constexpr size_t kPingDns = 2;

}  // namespace tablo
