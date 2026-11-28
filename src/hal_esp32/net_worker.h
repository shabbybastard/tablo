#pragma once

#include <atomic>
#include <cstdint>

#include "core/parsers.h"
#include "docker_client.h"
#include "miio_client.h"
#include "opencode_client.h"
#include "settings_nvs.h"
#include "transmission_client.h"
#include "wifi_manager.h"
#include "web_server.h"

namespace tablo {

class NetWorker {
 public:
  NetWorker(NvsSettings& settings, WifiManager& wifi);
  void begin();
  void request_update_check();
  void request_install_update();
  void request_weather_refresh();
  void request_timezone_apply();
  void request_wifi_scan();
  void request_external_refresh();
  void reset_external_session();
  void request_docker_refresh();
  void request_transmission_refresh();
  void request_opencode_refresh();

 private:
  static void task_entry(void* arg);
  void run();

  void update_clock(bool force);
  void update_wifi_state();
  void fetch_weather(const Settings& settings);
  void run_wifi_scan();
  void update_pings(const Settings& settings);
  void check_ota(const Settings& settings, bool force);
  void maybe_install_ota(const Settings& settings);
  void sync_external_config(const Settings& settings);
  void poll_external(const Settings& settings);
  void poll_docker(const Settings& settings);
  void poll_transmission(const Settings& settings);
  void poll_opencode(const Settings& settings);
  bool settings_unchanged(uint32_t generation) const;

  NvsSettings& settings_;
  WifiManager& wifi_;
  WebServerService web_;

  std::atomic<bool> request_update_{false};
  std::atomic<bool> request_install_{false};
  std::atomic<bool> request_weather_{false};
  std::atomic<bool> request_timezone_{false};
  std::atomic<bool> request_scan_{false};
  std::atomic<bool> request_external_{false};
  std::atomic<bool> reset_external_{false};
  std::atomic<bool> request_docker_{false};
  std::atomic<bool> request_transmission_{false};
  std::atomic<bool> request_opencode_{false};

  MiioClient miio_;
  char external_model_[32] = {};
  DockerClient docker_;
  TransmissionClient transmission_;
  OpenCodeClient opencode_;

  ManifestInfo manifest_{};
  bool manifest_valid_ = false;

  uint32_t last_clock_ms_ = 0;
  uint32_t last_wifi_ms_ = 0;
  uint32_t last_ping_ms_ = 0;
  uint32_t next_weather_ms_ = 0;
  uint32_t next_ota_ms_ = 0;
  uint32_t next_ntp_ms_ = 0;
  uint32_t next_external_ms_ = 0;
  uint32_t next_docker_ms_ = 0;
  uint32_t next_transmission_ms_ = 0;
  uint32_t next_opencode_ms_ = 0;
  uint32_t last_ntp_log_ms_ = 0;
  uint32_t last_heap_log_ms_ = 0;
  uint8_t weather_fail_count_ = 0;
  uint8_t ota_fail_count_ = 0;
  uint8_t external_fail_count_ = 0;
  uint8_t docker_fail_count_ = 0;
  uint8_t transmission_fail_count_ = 0;
  uint8_t opencode_fail_count_ = 0;
  bool ntp_started_ = false;
  bool wifi_was_connected_ = false;
  bool time_valid_ = false;
  bool boot_ota_checked_ = false;
};

}  // namespace tablo
