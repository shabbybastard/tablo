#include "platform_esp32.h"

#include <Arduino.h>

#include <atomic>
#include <cstdio>
#include <cstring>

#include "backlight.h"
#include "core/docker.h"
#include "core/miio.h"
#include "core/platform.h"
#include "core/settings_validate.h"
#include "core/state_store.h"
#include "log_ring.h"

namespace tablo {
namespace {
template <typename T>
class AtomicPtr {
 public:
  AtomicPtr() = default;
  AtomicPtr& operator=(T* value) {
    value_.store(value, std::memory_order_release);
    return *this;
  }
  T* operator->() const { return value_.load(std::memory_order_acquire); }
  operator T*() const { return value_.load(std::memory_order_acquire); }

 private:
  std::atomic<T*> value_{nullptr};
};

AtomicPtr<NvsSettings> g_settings;
AtomicPtr<NetWorker> g_net;
std::atomic<uint32_t> g_actions{0};

void publish_purifier_interval(uint16_t interval_s) {
  if (g_state.snapshot().purifier_interval_s == interval_s) return;
  g_state.update_purifier_interval(interval_s);
}

void set_config_status(char* status, size_t cap, bool enabled,
                       bool configured) {
  std::snprintf(status, cap, "%s",
                !enabled ? "Выключено"
                         : (!configured ? "Не настроено" : "Ожидание опроса"));
}

class Esp32Platform final : public IPlatform {
 public:
  void setBrightness(uint8_t percent) override {
    percent = clamp_brightness_percent(percent);
    g_state.update_brightness(percent);
    apply_current_backlight();
    if (g_settings) g_settings->set_brightness(percent);
    LOGI("ui: brightness=%u%%", static_cast<unsigned>(percent));
  }

  void setNightMode(bool on) override {
    AppState state = g_state.snapshot();
    if (state.schedule.enabled) {
      LOGW("ui: manual night mode ignored while schedule is enabled");
      return;
    }
    state.night_mode = on;
    state.display_mode = on ? DisplayMode::Night : DisplayMode::Day;
    g_state.update_night_mode(on, state.display_mode);
    apply_current_backlight();
    if (g_settings) g_settings->set_night_mode(on);
    LOGI("ui: night mode=%s", on ? "on" : "off");
  }

  void setNightSchedule(const NightSchedule& schedule) override {
    if (!g_settings) return;
    g_settings->set_schedule(schedule);

    AppState state = g_state.snapshot();
    state.schedule = schedule;
    const Settings settings = g_settings->get();
    const uint16_t minute = state.time.valid
                                ? static_cast<uint16_t>(state.time.hour) * 60U +
                                      state.time.minute
                                : 0;
    const DisplayMode mode =
        schedule.enabled
            ? display_mode_for(schedule, minute, state.time.valid)
            : (settings.night_mode ? DisplayMode::Night : DisplayMode::Day);
    state.display_mode = mode;
    state.night_mode = mode == DisplayMode::Night;
    g_state.update_display(mode, state.night_mode, schedule);
    apply_current_backlight();
    LOGI("ui: schedule %s, evening=%u night=%u day=%u",
         schedule.enabled ? "enabled" : "disabled",
         static_cast<unsigned>(schedule.evening_min),
         static_cast<unsigned>(schedule.night_min),
         static_cast<unsigned>(schedule.day_min));
  }

  void setScheduleBrightness(uint8_t evening, uint8_t night) override {
    if (g_settings == nullptr) return;
    g_settings->set_schedule_brightness(evening, night);
    const Settings settings = g_settings->get();
    g_state.update_schedule_brightness(settings.evening_brightness,
                                       settings.night_brightness);
    apply_current_backlight();
    LOGI("ui: brightness day=%u evening=%u night=%u",
         static_cast<unsigned>(settings.brightness),
         static_cast<unsigned>(settings.evening_brightness),
         static_cast<unsigned>(settings.night_brightness));
  }

  void setTimezone(const char* timezone) override {
    if (timezone == nullptr || timezone[0] == '\0') return;
    if (g_settings) g_settings->set_timezone(timezone);
    const Settings settings = g_settings ? g_settings->get() : Settings{};
    g_state.update_options(settings.date_format, settings.weather_enabled,
                           settings.timezone);
    if (g_net) g_net->request_timezone_apply();
    LOGI("ui: timezone=%s", timezone);
  }

  void setDateFormat(DateFormat format) override {
    if (g_settings) g_settings->set_date_format(format);
    const Settings settings = g_settings ? g_settings->get() : Settings{};
    g_state.update_options(settings.date_format, settings.weather_enabled,
                           settings.timezone);
    LOGI("ui: date format=%u", static_cast<unsigned>(format));
  }

  void setWeatherEnabled(bool enabled) override {
    if (g_settings) g_settings->set_weather_enabled(enabled);
    const Settings settings = g_settings ? g_settings->get() : Settings{};
    g_state.update_options(settings.date_format, settings.weather_enabled,
                           settings.timezone);
    if (!enabled) {
      WeatherInfo weather;
      snprintf(weather.status, sizeof(weather.status), "Погода выключена");
      g_state.update_weather(weather);
    } else if (g_net) {
      g_net->request_weather_refresh();
    }
    LOGI("ui: weather=%s", enabled ? "on" : "off");
  }

  void requestWifiScan() override {
    g_state.update_wifi_status("");
    if (g_net) g_net->request_wifi_scan();
  }

  void setExternalConfig(bool enabled, const char* ip,
                         const char* token) override {
    if (g_settings == nullptr) return;
    g_settings->set_external(enabled, ip, token);
    const Settings settings = g_settings->get();

    ExternalInfo info = g_state.snapshot().external;
    info.enabled = settings.purifier_enabled;
    std::snprintf(info.ip, sizeof(info.ip), "%s", settings.purifier_ip);
    info.token_set = settings.purifier_token[0] != '\0';

    uint8_t token_bytes[kMiioTokenBytes] = {};
    const bool token_ok =
        miio_parse_token(settings.purifier_token, token_bytes);
    info.configured =
        miio_valid_ipv4(settings.purifier_ip) && token_ok;

    info.valid = false;
    info.online = false;
    info.power_valid = false;
    info.mode = -1;
    info.fan_level = -1;
    info.pm25 = -1;
    info.temperature_valid = false;
    info.humidity_valid = false;
    info.filter_life = -1;
    info.tvoc = -1;

    if (!info.enabled) {
      std::snprintf(info.status, sizeof(info.status), "Выключено");
    } else if (!info.configured) {
      std::snprintf(info.status, sizeof(info.status), "Не настроено");
    } else {
      std::snprintf(info.status, sizeof(info.status), "Ожидание опроса");
    }
    g_state.update_external(info);

    if (g_net != nullptr) {
      g_net->reset_external_session();
      g_net->request_external_refresh();
    }
    LOGI("ui: external enabled=%s ip=%s token=%s",
         info.enabled ? "on" : "off", info.ip,
         info.token_set ? "set" : "missing");
  }

  void requestExternalRefresh() override {
    if (g_net != nullptr) g_net->request_external_refresh();
  }

  void setPurifierInterval(uint16_t interval_s) override {
    if (g_settings == nullptr) return;
    g_settings->set_purifier_interval(interval_s);
    const Settings settings = g_settings->get();
    publish_purifier_interval(settings.purifier_interval_s);
    LOGI("ui: purifier interval=%u s",
         static_cast<unsigned>(settings.purifier_interval_s));
  }

  void setRotation(bool enabled, uint16_t interval_s) override {
    if (g_settings != nullptr) {
      g_settings->set_rotation(enabled, interval_s);
    }
    const Settings settings =
        g_settings != nullptr ? g_settings->get() : Settings{};
    const bool applied_enabled =
        g_settings != nullptr ? settings.rotation_enabled : enabled;
    const uint16_t applied_interval =
        g_settings != nullptr ? settings.rotation_interval_s : interval_s;
    g_state.update_rotation(applied_enabled, applied_interval);
    LOGI("ui: rotation=%s interval=%u s", applied_enabled ? "on" : "off",
         static_cast<unsigned>(applied_interval));
  }

  void setDockerConfig(bool enabled, const char* url, const char* token,
                       uint16_t interval_s) override {
    if (g_settings == nullptr) return;
    const Settings before = g_settings->get();
    g_settings->set_docker(enabled, url, token, interval_s);
    const Settings settings = g_settings->get();

    const bool reset = before.docker_enabled != settings.docker_enabled ||
                       std::strcmp(before.docker_url, settings.docker_url) != 0 ||
                       std::strcmp(before.docker_token, settings.docker_token) !=
                           0;
    DockerInfo info = reset ? DockerInfo{} : g_state.snapshot().docker;
    info.enabled = settings.docker_enabled;
    info.configured = settings_valid_url(settings.docker_url);
    info.interval_s = settings.docker_interval_s;
    std::snprintf(info.url, sizeof(info.url), "%s", settings.docker_url);
    info.token_set = settings.docker_token[0] != '\0';
    const uint8_t selected_count = settings.docker_selected_count < 5
                                       ? settings.docker_selected_count
                                       : 5;
    info.selected_count = selected_count;
    for (uint8_t i = 0; i < selected_count; ++i) {
      std::snprintf(info.selected[i], sizeof(info.selected[i]), "%s",
                    settings.docker_selected[i]);
    }
    if (reset || !info.valid) {
      set_config_status(info.status, sizeof(info.status), info.enabled,
                        info.configured);
    }
    g_state.update_docker(info);
    if (g_net != nullptr) g_net->request_docker_refresh();
    LOGI("ui: docker enabled=%s token=%s interval=%u",
         info.enabled ? "on" : "off",
         info.token_set ? "set" : "missing",
         static_cast<unsigned>(info.interval_s));
  }

  void setDockerSelection(const char* const* names, uint8_t count) override {
    if (g_settings == nullptr) return;
    g_settings->set_docker_selection(names, count);
    const Settings settings = g_settings->get();
    const uint8_t selected_count = settings.docker_selected_count < 5
                                       ? settings.docker_selected_count
                                       : 5;
    const char* selected[5] = {};
    for (uint8_t i = 0; i < selected_count; ++i) {
      selected[i] = settings.docker_selected[i];
    }
    DockerInfo info = g_state.snapshot().docker;
    docker_apply_selection(info, selected, selected_count);
    info.selected_count = selected_count;
    g_state.update_docker(info);
    if (g_net != nullptr) g_net->request_docker_refresh();
    LOGI("ui: docker selected=%u", static_cast<unsigned>(info.selected_count));
  }

  void setTransmissionConfig(bool enabled, const char* url, const char* user,
                             const char* password,
                             uint16_t interval_s) override {
    if (g_settings == nullptr) return;
    const Settings before = g_settings->get();
    g_settings->set_transmission(enabled, url, user, password, interval_s);
    const Settings settings = g_settings->get();

    const bool reset =
        before.transmission_enabled != settings.transmission_enabled ||
        std::strcmp(before.transmission_url, settings.transmission_url) != 0 ||
        std::strcmp(before.transmission_user, settings.transmission_user) != 0 ||
        std::strcmp(before.transmission_password,
                    settings.transmission_password) != 0;
    TransmissionInfo info =
        reset ? TransmissionInfo{} : g_state.snapshot().transmission;
    info.enabled = settings.transmission_enabled;
    info.configured = settings_valid_url(settings.transmission_url);
    info.interval_s = settings.transmission_interval_s;
    std::snprintf(info.url, sizeof(info.url), "%s", settings.transmission_url);
    std::snprintf(info.user, sizeof(info.user), "%s",
                  settings.transmission_user);
    info.password_set = settings.transmission_password[0] != '\0';
    if (reset || !info.valid) {
      set_config_status(info.status, sizeof(info.status), info.enabled,
                        info.configured);
    }
    g_state.update_transmission(info);
    if (g_net != nullptr) g_net->request_transmission_refresh();
    LOGI("ui: transmission enabled=%s user=%s pass=%s interval=%u",
         info.enabled ? "on" : "off",
         info.user[0] != '\0' ? "set" : "none",
         info.password_set ? "set" : "missing",
         static_cast<unsigned>(info.interval_s));
  }

  void setOpenCodeConfig(bool enabled, const char* url, const char* token,
                           uint16_t interval_s) override {
    if (g_settings == nullptr) return;
    const Settings before = g_settings->get();
    g_settings->set_opencode(enabled, url, token, interval_s);
    const Settings settings = g_settings->get();

    const bool reset =
        before.opencode_enabled != settings.opencode_enabled ||
        std::strcmp(before.opencode_url, settings.opencode_url) != 0 ||
        std::strcmp(before.opencode_token, settings.opencode_token) != 0;
    OpenCodeInfo info = reset ? OpenCodeInfo{} : g_state.snapshot().opencode;
    info.enabled = settings.opencode_enabled;
    info.configured = settings_valid_url(settings.opencode_url);
    info.interval_s = settings.opencode_interval_s;
    std::snprintf(info.url, sizeof(info.url), "%s", settings.opencode_url);
    info.token_set = settings.opencode_token[0] != '\0';
    if (reset || !info.valid) {
      set_config_status(info.status, sizeof(info.status), info.enabled,
                        info.configured);
    }
    g_state.update_opencode(info);
    if (g_net != nullptr) g_net->request_opencode_refresh();
    LOGI("ui: opencode enabled=%s token=%s interval=%u",
         info.enabled ? "on" : "off",
         info.token_set ? "set" : "missing",
         static_cast<unsigned>(info.interval_s));
  }

  void clearSecret(SecretTarget target) override {
    if (g_settings == nullptr) return;
    switch (target) {
      case SecretTarget::Purifier:
        g_settings->clear_external_token();
        break;
      case SecretTarget::Docker:
        g_settings->clear_docker_token();
        break;
      case SecretTarget::Transmission:
        g_settings->clear_transmission_password();
        break;
      case SecretTarget::OpenCode:
        g_settings->clear_opencode_token();
        break;
    }
    if (!g_settings->save_current()) {
      LOGW("ui: secret removal not persisted yet");
    }
    const Settings settings = g_settings->get();
    if (target == SecretTarget::Purifier) {
      ExternalInfo info = g_state.snapshot().external;
      info.enabled = false;
      info.token_set = false;
      info.configured = false;
      std::snprintf(info.status, sizeof(info.status), "Выключено");
      g_state.update_external(info);
    } else if (target == SecretTarget::Docker) {
      DockerInfo info = g_state.snapshot().docker;
      info.token_set = false;
      g_state.update_docker(info);
    } else if (target == SecretTarget::Transmission) {
      TransmissionInfo info = g_state.snapshot().transmission;
      info.password_set = false;
      g_state.update_transmission(info);
    } else {
      OpenCodeInfo info = g_state.snapshot().opencode;
      info.token_set = false;
      g_state.update_opencode(info);
    }
    (void)settings;
    LOGI("ui: secret cleared");
  }

  void requestDockerRefresh() override {
    if (g_net != nullptr) g_net->request_docker_refresh();
  }

  void requestTransmissionRefresh() override {
    if (g_net != nullptr) g_net->request_transmission_refresh();
  }

  void requestOpenCodeRefresh() override {
    if (g_net != nullptr) g_net->request_opencode_refresh();
  }

  void connectWifi(const char* ssid, const char* password) override {
    if (!g_settings || ssid == nullptr || ssid[0] == '\0') return;
    Settings settings = g_settings->get();
    snprintf(settings.wifi_ssid, sizeof(settings.wifi_ssid), "%s", ssid);
    snprintf(settings.wifi_password, sizeof(settings.wifi_password), "%s",
             password != nullptr ? password : "");
    if (!g_settings->save_checked(settings)) {
      g_state.update_wifi_status("Не удалось сохранить Wi-Fi");
      LOGE("ui: failed to save Wi-Fi credentials");
      return;
    }
    g_state.update_wifi_identity(ssid, "Сохранено, перезагрузка...");
    LOGI("ui: wifi credentials saved for '%s', rebooting", ssid);
    reboot();
  }

  void checkForUpdates() override {
    if (g_net) g_net->request_update_check();
    OtaInfo ota = g_state.snapshot().ota;
    snprintf(ota.status, sizeof(ota.status), "Проверка обновлений...");
    g_state.update_ota(ota);
  }

  void installUpdate() override {
    if (g_net) g_net->request_install_update();
  }

  void reboot() override {
    LOGI("ui: reboot requested");
    if (g_settings != nullptr && !g_settings->save_current()) {
      LOGE("ui: reboot cancelled, settings save failed");
      return;
    }
    delay(150);
    ESP.restart();
  }

  void requestAction(PlatformAction action) override {
    const uint32_t bit = 1u << static_cast<uint32_t>(action);
    g_actions.fetch_or(bit, std::memory_order_release);
  }
};

Esp32Platform& instance() {
  static Esp32Platform p;
  return p;
}
}  // namespace

IPlatform& platform() { return instance(); }

void platform_bind(NvsSettings* settings, NetWorker* net) {
  g_settings = settings;
  g_net = net;
}

uint32_t platform_take_actions() {
  return g_actions.exchange(0, std::memory_order_acq_rel);
}

}  // namespace tablo
