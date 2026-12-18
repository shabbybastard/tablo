#include "core/platform.h"

#include <cstdio>
#include <cstring>

#include "core/docker.h"
#include "core/miio.h"
#include "core/state_store.h"

namespace tablo {
namespace {
int g_reboots = 0;
int g_last_action = -1;
int g_external_calls = 0;
int g_rotation_calls = 0;
int g_purifier_interval = 0;
int g_docker_calls = 0;
int g_docker_selection_calls = 0;
int g_transmission_calls = 0;
int g_opencode_calls = 0;
int g_service_refresh_calls = 0;

bool valid_url(const char* url) {
  if (url == nullptr) return false;
  return (std::strncmp(url, "http://", 7) == 0 && url[7] != '\0') ||
         (std::strncmp(url, "https://", 8) == 0 && url[8] != '\0');
}

void fill_docker_sample(DockerInfo& docker, uint32_t uptime_s) {
  docker.valid = true;
  docker.online = true;
  docker.count = 6;
  docker.running = 6;
  const char* const names[6] = {"nextcloud", "immich", "traefik",
                                "grafana", "vaultwarden", "paperless"};
  for (size_t i = 0; i < kMaxDockerContainers; ++i) {
    std::snprintf(docker.containers[i].name,
                  sizeof(docker.containers[i].name), "%s", names[i]);
    std::snprintf(docker.containers[i].state,
                  sizeof(docker.containers[i].state), "up");
  }
  docker.resources_valid = true;
  docker.cpu_pct = 18;
  docker.ram_pct = 41;
  docker.updated_uptime_s = uptime_s;
  std::snprintf(docker.status, sizeof(docker.status), "Подключено");
}

void fill_transmission_sample(TransmissionInfo& tx, uint32_t uptime_s) {
  tx.valid = true;
  tx.online = true;
  tx.down_bps = 4200000;
  tx.up_bps = 320000;
  tx.active = 2;
  tx.queued = 5;
  tx.downloaded_bytes = 1200000000ULL;
  tx.total_bytes = 1800000000ULL;
  tx.progress_pct = 68;
  tx.torrent_valid = true;
  std::snprintf(tx.torrent_name, sizeof(tx.torrent_name), "ubuntu-24.04.iso");
  tx.updated_uptime_s = uptime_s;
  std::snprintf(tx.status, sizeof(tx.status), "Подключено");
}

void fill_opencode_sample(OpenCodeInfo& opencode, uint32_t uptime_s) {
  opencode.valid = true;
  opencode.online = true;
  opencode.stale = false;
  std::snprintf(opencode.overall, sizeof(opencode.overall), "operational");
  std::snprintf(opencode.components[0], sizeof(opencode.components[0]),
                "operational");
  std::snprintf(opencode.components[1], sizeof(opencode.components[1]),
                "operational");
  const uint8_t remaining[kOpenCodeUsageMeterCount] = {60, 25, 10};
  for (size_t i = 0; i < kOpenCodeUsageMeterCount; ++i) {
    opencode.usage[i].remaining_pct = remaining[i];
    opencode.usage[i].valid = true;
  }
  opencode.updated_uptime_s = uptime_s;
  std::snprintf(opencode.status, sizeof(opencode.status), "Подключено");
}

class TestPlatform final : public IPlatform {
 public:
  void setBrightness(uint8_t percent) override {
    AppState state = g_state.snapshot();
    state.brightness = clamp_brightness_percent(percent);
    g_state.set(state);
  }

  void setNightMode(bool on) override {
    AppState state = g_state.snapshot();
    state.night_mode = on;
    state.display_mode = on ? DisplayMode::Night : DisplayMode::Day;
    g_state.set(state);
  }

  void setNightSchedule(const NightSchedule& schedule) override {
    AppState state = g_state.snapshot();
    state.schedule = schedule;
    g_state.set(state);
  }

  void setScheduleBrightness(uint8_t evening, uint8_t night) override {
    g_state.update_schedule_brightness(evening, night);
  }

  void setBacklightConfig(uint16_t pwm_hz, uint8_t min_duty) override {
    g_state.update_backlight_config(pwm_hz, min_duty);
  }

  void setTimezone(const char* timezone) override {
    AppState state = g_state.snapshot();
    std::snprintf(state.timezone, sizeof(state.timezone), "%s", timezone);
    g_state.update_options(state.date_format, state.weather_enabled,
                           state.timezone);
  }

  void setDateFormat(DateFormat format) override {
    AppState state = g_state.snapshot();
    g_state.update_options(format, state.weather_enabled, state.timezone);
  }

  void setWeatherEnabled(bool enabled) override {
    AppState state = g_state.snapshot();
    g_state.update_options(state.date_format, enabled, state.timezone);
    if (!enabled) {
      WeatherInfo weather;
      std::snprintf(weather.status, sizeof(weather.status), "Погода выключена");
      g_state.update_weather(weather);
    }
  }

  void setExternalConfig(bool enabled, const char* ip,
                         const char* token) override {
    ++g_external_calls;
    AppState state = g_state.snapshot();
    ExternalInfo& external = state.external;
    external.enabled = enabled;
    if (ip != nullptr) {
      std::snprintf(external.ip, sizeof(external.ip), "%s", ip);
    }
    if (token != nullptr && token[0] != '\0') {
      external.token_set = true;
    }
    external.configured = miio_valid_ipv4(external.ip) && external.token_set;
    external.valid = external.enabled && external.configured;
    external.online = external.valid;
    external.pm25 = external.valid ? 12 : -1;
    external.temperature = 23;
    external.temperature_valid = external.valid;
    external.humidity = 45;
    external.humidity_valid = external.valid;
    external.filter_life = external.valid ? 80 : -1;
    external.mode = external.valid ? 0 : -1;
    external.fan_level = external.valid ? 1 : -1;
    std::snprintf(external.status, sizeof(external.status), "%s",
                  external.valid ? "Подключено" : "Не настроено");
    g_state.set(state);
  }

  void requestExternalRefresh() override { ++g_external_calls; }

  void setPurifierInterval(uint16_t interval_s) override {
    g_purifier_interval = interval_s;
    AppState state = g_state.snapshot();
    state.purifier_interval_s = interval_s;
    g_state.set(state);
  }

  void setRotation(bool enabled, uint16_t interval_s) override {
    ++g_rotation_calls;
    AppState state = g_state.snapshot();
    state.rotation_enabled = enabled;
    state.rotation_interval_s = interval_s;
    g_state.set(state);
  }

  void setNoteEnabled(bool enabled) override {
    AppState state = g_state.snapshot();
    state.note_enabled = enabled;
    g_state.set(state);
  }

  void setDockerConfig(bool enabled, const char* url, const char* token,
                       uint16_t interval_s) override {
    ++g_docker_calls;
    AppState state = g_state.snapshot();
    DockerInfo& docker = state.docker;
    docker.enabled = enabled;
    docker.interval_s = interval_s;
    if (url != nullptr) {
      std::snprintf(docker.url, sizeof(docker.url), "%s", url);
    }
    if (token != nullptr && token[0] != '\0') {
      docker.token_set = true;
    }
    docker.configured = valid_url(docker.url);
    if (!enabled) {
      docker.valid = false;
      docker.online = false;
      std::snprintf(docker.status, sizeof(docker.status), "Выключено");
    } else if (!docker.configured) {
      docker.valid = false;
      docker.online = false;
      std::snprintf(docker.status, sizeof(docker.status), "Не настроено");
    } else {
      fill_docker_sample(docker, state.uptime_s);
    }
    g_state.set(state);
  }

  void setDockerSelection(const char* const* names, uint8_t count) override {
    ++g_docker_selection_calls;
    AppState state = g_state.snapshot();
    docker_apply_selection(state.docker, names, count);
    g_state.set(state);
  }

  void setTransmissionConfig(bool enabled, const char* url, const char* user,
                             const char* password,
                             uint16_t interval_s) override {
    ++g_transmission_calls;
    AppState state = g_state.snapshot();
    TransmissionInfo& tx = state.transmission;
    tx.enabled = enabled;
    tx.interval_s = interval_s;
    if (url != nullptr) {
      std::snprintf(tx.url, sizeof(tx.url), "%s", url);
    }
    if (user != nullptr) {
      std::snprintf(tx.user, sizeof(tx.user), "%s", user);
    }
    if (password != nullptr && password[0] != '\0') {
      tx.password_set = true;
    }
    tx.configured = valid_url(tx.url);
    if (!enabled) {
      tx.valid = false;
      tx.online = false;
      std::snprintf(tx.status, sizeof(tx.status), "Выключено");
    } else if (!tx.configured) {
      tx.valid = false;
      tx.online = false;
      std::snprintf(tx.status, sizeof(tx.status), "Не настроено");
    } else {
      fill_transmission_sample(tx, state.uptime_s);
    }
    g_state.set(state);
  }

  void setOpenCodeConfig(bool enabled, const char* url, const char* token,
                           uint16_t interval_s) override {
    ++g_opencode_calls;
    AppState state = g_state.snapshot();
    OpenCodeInfo& opencode = state.opencode;
    opencode.enabled = enabled;
    opencode.interval_s = interval_s;
    if (url != nullptr) {
      std::snprintf(opencode.url, sizeof(opencode.url), "%s", url);
    }
    if (token != nullptr && token[0] != '\0') {
      opencode.token_set = true;
    }
    opencode.configured = valid_url(opencode.url);
    if (!enabled) {
      opencode.valid = false;
      opencode.online = false;
      std::snprintf(opencode.status, sizeof(opencode.status), "Выключено");
    } else if (!opencode.configured) {
      opencode.valid = false;
      opencode.online = false;
      std::snprintf(opencode.status, sizeof(opencode.status), "Не настроено");
    } else {
      fill_opencode_sample(opencode, state.uptime_s);
    }
    g_state.set(state);
  }

  void clearSecret(SecretTarget target) override {
    AppState state = g_state.snapshot();
    switch (target) {
      case SecretTarget::Purifier:
        state.external.enabled = false;
        state.external.token_set = false;
        state.external.configured = false;
        std::snprintf(state.external.status, sizeof(state.external.status),
                      "Выключено");
        break;
      case SecretTarget::Docker:
        state.docker.token_set = false;
        break;
      case SecretTarget::Transmission:
        state.transmission.password_set = false;
        break;
      case SecretTarget::OpenCode:
        state.opencode.token_set = false;
        break;
    }
    g_state.set(state);
  }

  void requestDockerRefresh() override { ++g_service_refresh_calls; }

  void requestTransmissionRefresh() override { ++g_service_refresh_calls; }

  void requestOpenCodeRefresh() override { ++g_service_refresh_calls; }

  void requestWifiScan() override {
    AppState state = g_state.snapshot();    WifiScanInfo scan;
    scan.generation = state.wifi_scan.generation + 1;
    scan.count = 1;
    std::snprintf(scan.entries[0].ssid, sizeof(scan.entries[0].ssid), "TestNet");
    scan.entries[0].rssi = -50;
    scan.entries[0].secure = true;
    g_state.update_wifi_scan(scan);
  }

  void connectWifi(const char*, const char*) override {}

  void checkForUpdates() override {
    AppState state = g_state.snapshot();
    state.ota.checked = true;
    state.ota.available = true;
    state.ota.downloading = false;
    std::snprintf(state.ota.status, sizeof(state.ota.status),
                  "Доступно обновление");
    g_state.set(state);
  }

  void installUpdate() override {
    AppState state = g_state.snapshot();
    state.ota.downloading = true;
    state.ota.progress = 0;
    std::snprintf(state.ota.status, sizeof(state.ota.status),
                  "Загрузка обновления");
    g_state.set(state);
  }

  void reboot() override {
    ++g_reboots;
    std::printf("[ui-test] platform::reboot() requested\n");
  }

  void requestAction(PlatformAction action) override {
    g_last_action = static_cast<int>(action);
  }
};
}  // namespace

IPlatform& platform() {
  static TestPlatform instance;
  return instance;
}

int test_platform_reboots() { return g_reboots; }

int test_platform_last_action() { return g_last_action; }

int test_platform_external_calls() { return g_external_calls; }

int test_platform_rotation_calls() { return g_rotation_calls; }


int test_platform_purifier_interval() { return g_purifier_interval; }

int test_platform_docker_calls() { return g_docker_calls; }
int test_platform_docker_selection_calls() {
  return g_docker_selection_calls;
}

int test_platform_transmission_calls() { return g_transmission_calls; }

int test_platform_opencode_calls() { return g_opencode_calls; }

int test_platform_service_refresh_calls() { return g_service_refresh_calls; }

}  // namespace tablo
