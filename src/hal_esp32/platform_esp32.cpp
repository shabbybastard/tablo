#include "platform_esp32.h"

#include <Arduino.h>

#include <atomic>
#include <cstdio>
#include <cstring>
#include <mutex>

#include "backlight.h"
#include "core/docker.h"
#include "core/miio.h"
#include "core/platform.h"
#include "core/settings_validate.h"
#include "core/state_store.h"
#include "flash_guard.h"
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
std::mutex g_pending_mutex;
bool g_pending_save = false;
bool g_pending_reboot = false;
bool g_pending_wifi = false;
Settings g_pending_wifi_settings;

void publish_deferred_wifi_error() {
  g_state.update_wifi_status("Не удалось сохранить Wi-Fi");
}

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

  void setBacklightConfig(uint16_t pwm_hz, uint8_t min_duty) override {
    if (pwm_hz < 100) pwm_hz = 100;
    if (pwm_hz > 20000) pwm_hz = 20000;
    if (min_duty < 1) min_duty = 1;
    if (min_duty > 100) min_duty = 100;
    if (!backlight_configure(pwm_hz, min_duty)) {
      const Settings current = g_settings ? g_settings->get() : Settings{};
      LOGW("ui: backlight configure failed, keeping %u Hz, min duty %u%%",
           static_cast<unsigned>(current.backlight_pwm_hz),
           static_cast<unsigned>(current.backlight_min_duty));
      return;
    }
    if (g_settings) g_settings->set_backlight_config(pwm_hz, min_duty);
    g_state.update_backlight_config(pwm_hz, min_duty);
    apply_current_backlight();
    LOGI("ui: backlight pwm=%u Hz, min duty=%u%%",
         static_cast<unsigned>(pwm_hz), static_cast<unsigned>(min_duty));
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

  void setNoteEnabled(bool enabled) override {
    if (g_settings != nullptr) {
      g_settings->set_note_enabled(enabled);
    }
    const bool applied =
        g_settings != nullptr ? g_settings->get().note_enabled : enabled;
    g_state.update_note_enabled(applied);
    LOGI("ui: note=%s", applied ? "on" : "off");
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
    const uint8_t selected_count =
        settings.docker_selected_count < kMaxDockerSelected
            ? settings.docker_selected_count
            : static_cast<uint8_t>(kMaxDockerSelected);
    info.selected_count = selected_count;
    for (uint8_t i = 0; i < selected_count; ++i) {
      std::snprintf(info.selected[i], sizeof(info.selected[i]), "%s",
                    docker_selected_at(settings, i));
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
    const uint8_t selected_count =
        settings.docker_selected_count < kMaxDockerSelected
            ? settings.docker_selected_count
            : static_cast<uint8_t>(kMaxDockerSelected);
    const char* selected[kMaxDockerSelected] = {};
    for (uint8_t i = 0; i < selected_count; ++i) {
      selected[i] = docker_selected_at(settings, i);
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
    {
      std::lock_guard<std::mutex> lock(g_pending_mutex);
      g_pending_save = true;
    }
    if (target == SecretTarget::Purifier) {
      ExternalInfo info = g_state.snapshot().external;
      info.enabled = false;
      info.token_set = false;
      info.configured = false;
      info.valid = false;
      info.online = false;
      std::snprintf(info.status, sizeof(info.status), "Выключено");
      g_state.update_external(info);
      if (g_net != nullptr) g_net->reset_external_session();
    } else if (target == SecretTarget::Docker) {
      DockerInfo info = g_state.snapshot().docker;
      info.token_set = false;
      g_state.update_docker(info);
      if (g_net != nullptr) g_net->request_docker_refresh();
    } else if (target == SecretTarget::Transmission) {
      TransmissionInfo info = g_state.snapshot().transmission;
      info.password_set = false;
      g_state.update_transmission(info);
      if (g_net != nullptr) g_net->request_transmission_refresh();
    } else {
      OpenCodeInfo info = g_state.snapshot().opencode;
      info.token_set = false;
      g_state.update_opencode(info);
      if (g_net != nullptr) g_net->request_opencode_refresh();
    }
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
    Settings next = g_settings->get();
    const int ssid_len =
        std::snprintf(next.wifi_ssid, sizeof(next.wifi_ssid), "%s", ssid);
    const int pass_len = std::snprintf(
        next.wifi_password, sizeof(next.wifi_password), "%s",
        password != nullptr ? password : "");
    if (ssid_len < 0 || ssid_len >= static_cast<int>(sizeof(next.wifi_ssid)) ||
        pass_len < 0 ||
        pass_len >= static_cast<int>(sizeof(next.wifi_password))) {
      g_state.update_wifi_status("Слишком длинный SSID или пароль");
      LOGE("ui: wifi credentials too long");
      return;
    }
    {
      std::lock_guard<std::mutex> lock(g_pending_mutex);
      g_pending_wifi_settings = next;
      g_pending_wifi = true;
    }
    g_state.update_wifi_identity(ssid, "Сохранено, перезагрузка...");
    LOGI("ui: wifi credentials queued for '%s'", ssid);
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
    LOGI("ui: reboot queued");
    std::lock_guard<std::mutex> lock(g_pending_mutex);
    g_pending_reboot = true;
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

void platform_process_deferred() {
  if (flash_busy()) return;  // keep all deferred flash work for after OTA
  bool do_wifi = false;
  bool do_save = false;
  bool do_reboot = false;
  Settings wifi_settings;
  {
    std::lock_guard<std::mutex> lock(g_pending_mutex);
    do_wifi = g_pending_wifi;
    if (do_wifi) {
      wifi_settings = g_pending_wifi_settings;
    } else {
      do_save = g_pending_save;
      g_pending_save = false;
      do_reboot = g_pending_reboot;
    }
  }
  if (do_wifi) {
    if (flash_busy()) return;  // keep pending; retry once OTA releases flash
    if (g_settings == nullptr) {
      publish_deferred_wifi_error();
      LOGE("ui: failed to save Wi-Fi credentials (settings unavailable)");
      return;
    }
    if (g_settings->migration_deferred()) {
      // PENDING_VERIFY OTA still defers the NVS migration write. Keep the
      // queued credentials and save after ota_confirm_pending().
      return;
    }
    const NvsSettings::SaveStatus status =
        g_settings->save_wifi_credentials(wifi_settings.wifi_ssid,
                                          wifi_settings.wifi_password);
    if (status == NvsSettings::SaveStatus::Deferred ||
        status == NvsSettings::SaveStatus::FlashBusy) {
      // Transient flash/OTA state: keep pending and retry on the next loop.
      return;
    }
    if (status != NvsSettings::SaveStatus::Ok) {
      bool newer_pending = false;
      {
        std::lock_guard<std::mutex> lock(g_pending_mutex);
        newer_pending =
            g_pending_wifi &&
            (std::strcmp(g_pending_wifi_settings.wifi_ssid,
                         wifi_settings.wifi_ssid) != 0 ||
             std::strcmp(g_pending_wifi_settings.wifi_password,
                         wifi_settings.wifi_password) != 0);
        if (!newer_pending) g_pending_wifi = false;
      }
      if (!newer_pending) publish_deferred_wifi_error();
      LOGE("ui: failed to save Wi-Fi credentials");
      return;
    }
    bool newer_pending = false;
    {
      std::lock_guard<std::mutex> lock(g_pending_mutex);
      // Keep a newer request queued if the UI changed credentials meanwhile.
      if (g_pending_wifi) {
        if (std::strcmp(g_pending_wifi_settings.wifi_ssid,
                        wifi_settings.wifi_ssid) == 0 &&
            std::strcmp(g_pending_wifi_settings.wifi_password,
                        wifi_settings.wifi_password) == 0) {
          g_pending_wifi = false;
        } else {
          newer_pending = true;
        }
      }
    }
    if (newer_pending) {
      // Save the latest credentials on the next main-loop iteration instead
      // of rebooting with a stale request still queued.
      return;
    }
    LOGI("ui: wifi credentials saved, rebooting");
    delay(150);
    ESP.restart();
    return;
  }
  if (do_reboot && g_settings != nullptr && g_settings->migration_deferred()) {
    // Keep the queued reboot until the pending OTA image confirms and flushes
    // the deferred NVS migration instead of retrying/logging every loop.
    return;
  }
  if (do_save && g_settings != nullptr) {
    if (!g_settings->save_current()) {
      LOGW("ui: deferred settings save failed");
    }
  }
  if (do_reboot) {
    if (g_settings != nullptr && !g_settings->save_current()) {
      // Keep the request pending so the next loop retries once flash is free.
      std::lock_guard<std::mutex> lock(g_pending_mutex);
      g_pending_reboot = true;
      LOGE("ui: reboot deferred, settings save failed");
      return;
    }
    {
      std::lock_guard<std::mutex> lock(g_pending_mutex);
      g_pending_reboot = false;
    }
    delay(150);
    ESP.restart();
  }
}

IPlatform& platform() { return instance(); }

void platform_bind(NvsSettings* settings, NetWorker* net) {
  g_settings = settings;
  g_net = net;
}

uint32_t platform_take_actions() {
  return g_actions.exchange(0, std::memory_order_acq_rel);
}

}  // namespace tablo
