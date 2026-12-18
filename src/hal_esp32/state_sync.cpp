#include "state_sync.h"

#include <cstdio>
#include <cstring>

#include "core/miio.h"
#include "core/settings_validate.h"

namespace tablo {
namespace {

uint16_t clamped_interval_s(uint16_t interval_s, uint16_t min_s,
                            uint16_t max_s) {
  if (interval_s < min_s) interval_s = min_s;
  if (interval_s > max_s) interval_s = max_s;
  return interval_s;
}

}  // namespace

void clear_docker_data(DockerInfo& info) {
  info.valid = false;
  info.online = false;
  info.count = 0;
  info.running = 0;
  info.available_count = 0;
  info.resources_valid = false;
  info.cpu_pct = 0;
  info.ram_pct = 0;
  info.updated_uptime_s = 0;
  for (size_t i = 0; i < kMaxDockerContainers; ++i) {
    info.containers[i].name[0] = '\0';
    info.containers[i].state[0] = '\0';
  }
  for (size_t i = 0; i < kMaxDockerAvailable; ++i) {
    info.available[i].name[0] = '\0';
    info.available[i].state[0] = '\0';
  }
}

void copy_docker_selection(const Settings& settings, DockerInfo& info) {
  const uint8_t count = settings.docker_selected_count < kMaxDockerSelected
                            ? settings.docker_selected_count
                            : static_cast<uint8_t>(kMaxDockerSelected);
  info.selected_count = count;
  for (size_t i = 0; i < kMaxDockerSelected; ++i) {
    std::snprintf(info.selected[i], sizeof(info.selected[i]), "%s",
                  i < count ? docker_selected_at(settings, i) : "");
  }
}

void clear_transmission_data(TransmissionInfo& info) {
  info.valid = false;
  info.online = false;
  info.down_bps = 0;
  info.up_bps = 0;
  info.active = 0;
  info.queued = 0;
  info.downloaded_bytes = 0;
  info.total_bytes = 0;
  info.torrent_name[0] = '\0';
  info.progress_pct = 0;
  info.torrent_valid = false;
  info.updated_uptime_s = 0;
}

void clear_opencode_data(OpenCodeInfo& info) {
  info.valid = false;
  info.online = false;
  info.overall[0] = '\0';
  info.stale = false;
  for (size_t i = 0; i < kOpenCodeComponentCount; ++i) {
    info.components[i][0] = '\0';
  }
  for (size_t i = 0; i < kOpenCodeUsageMeterCount; ++i) {
    info.usage[i] = OpenCodeUsageMeter{};
  }
  info.updated_uptime_s = 0;
}

void apply_settings_to_state(const Settings& settings, AppState& state) {
  ExternalInfo info = state.external;
  info.enabled = settings.purifier_enabled;
  std::snprintf(info.ip, sizeof(info.ip), "%s", settings.purifier_ip);
  info.token_set = settings.purifier_token[0] != '\0';

  uint8_t token[kMiioTokenBytes] = {};
  const bool token_ok = miio_parse_token(settings.purifier_token, token);
  const bool ip_ok = miio_valid_ipv4(settings.purifier_ip);
  info.configured = ip_ok && token_ok;

  if (!info.enabled) {
    info.valid = false;
    info.online = false;
    std::snprintf(info.status, sizeof(info.status), "Выключено");
  } else if (!info.configured) {
    info.valid = false;
    info.online = false;
    std::snprintf(info.status, sizeof(info.status), "Не настроено");
  } else if (!info.valid) {
    std::snprintf(info.status, sizeof(info.status), "Ожидание опроса");
  }
  state.external = info;

  DockerInfo docker = state.docker;
  docker.enabled = settings.docker_enabled;
  std::snprintf(docker.url, sizeof(docker.url), "%s", settings.docker_url);
  docker.token_set = settings.docker_token[0] != '\0';
  docker.interval_s = clamped_interval_s(settings.docker_interval_s, 30, 3600);
  docker.configured = settings_valid_url(settings.docker_url);
  copy_docker_selection(settings, docker);
  if (!docker.enabled) {
    clear_docker_data(docker);
    std::snprintf(docker.status, sizeof(docker.status), "Выключено");
  } else if (!docker.configured) {
    clear_docker_data(docker);
    std::snprintf(docker.status, sizeof(docker.status), "Не настроено");
  } else if (!docker.valid) {
    std::snprintf(docker.status, sizeof(docker.status), "Ожидание опроса");
  }
  state.docker = docker;

  TransmissionInfo transmission = state.transmission;
  transmission.enabled = settings.transmission_enabled;
  std::snprintf(transmission.url, sizeof(transmission.url), "%s",
                settings.transmission_url);
  std::snprintf(transmission.user, sizeof(transmission.user), "%s",
                settings.transmission_user);
  transmission.password_set = settings.transmission_password[0] != '\0';
  transmission.interval_s =
      clamped_interval_s(settings.transmission_interval_s, 10, 600);
  transmission.configured = settings_valid_url(settings.transmission_url);
  if (!transmission.enabled) {
    clear_transmission_data(transmission);
    std::snprintf(transmission.status, sizeof(transmission.status),
                  "Выключено");
  } else if (!transmission.configured) {
    clear_transmission_data(transmission);
    std::snprintf(transmission.status, sizeof(transmission.status),
                  "Не настроено");
  } else if (!transmission.valid) {
    std::snprintf(transmission.status, sizeof(transmission.status),
                  "Ожидание опроса");
  }
  state.transmission = transmission;

  OpenCodeInfo opencode = state.opencode;
  opencode.enabled = settings.opencode_enabled;
  std::snprintf(opencode.url, sizeof(opencode.url), "%s",
                settings.opencode_url);
  opencode.token_set = settings.opencode_token[0] != '\0';
  opencode.interval_s =
      clamped_interval_s(settings.opencode_interval_s, 30, 3600);
  opencode.configured = settings_valid_url(settings.opencode_url);
  if (!opencode.enabled) {
    clear_opencode_data(opencode);
    std::snprintf(opencode.status, sizeof(opencode.status), "Выключено");
  } else if (!opencode.configured) {
    clear_opencode_data(opencode);
    std::snprintf(opencode.status, sizeof(opencode.status), "Не настроено");
  } else if (!opencode.valid) {
    std::snprintf(opencode.status, sizeof(opencode.status),
                  "Ожидание опроса");
  }
  state.opencode = opencode;

  state.rotation_enabled = settings.rotation_enabled;
  state.rotation_interval_s =
      clamped_interval_s(settings.rotation_interval_s, 10, 300);
  state.note_enabled = settings.note_enabled;
  state.purifier_interval_s =
      clamped_interval_s(settings.purifier_interval_s, 60, 3600);
  state.backlight_pwm_hz = settings.backlight_pwm_hz;
  state.backlight_min_duty = settings.backlight_min_duty;
}

}  // namespace tablo
