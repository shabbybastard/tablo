#include "docker_client.h"

#include <Arduino.h>

#include <cstdio>
#include <cstring>

#include "core/docker.h"
#include "http_client.h"

namespace tablo {
namespace {

constexpr size_t kListMaxBody = 65536;
constexpr size_t kInfoMaxBody = 16384;
constexpr size_t kStatsMaxBody = 16384;
constexpr uint16_t kStatsTimeoutMs = 2500;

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

String join_url(const char* base_url, const char* path) {
  String url(base_url);
  while (url.endsWith("/")) {
    url.remove(url.length() - 1);
  }
  url += path;
  return url;
}

}  // namespace

bool DockerClient::poll(const char* base_url, const char* token,
                        const char* const* selected, uint8_t selected_count,
                        DockerInfo& info, char* error, size_t error_cap) {
  set_error(error, error_cap, "");
  if (!usable_url(base_url)) {
    set_error(error, error_cap, "Неверный URL");
    return false;
  }

  HttpRequestOptions options;
  options.max_body = kListMaxBody;
  options.connect_timeout_ms = 6000;
  options.read_timeout_ms = 8000;
  options.bearer_token = token;

  HttpResponse response;
  if (!http_request(join_url(base_url, "/containers/json?all=1"), options,
                    response)) {
    set_error(error, error_cap, "Нет связи");
    return false;
  }
  if (response.status != 200) {
    set_http_error(response.status, error, error_cap);
    return false;
  }

  DockerContainerList list;
  if (!docker_parse_containers(response.body.c_str(), response.body.length(),
                               list)) {
    set_error(error, error_cap, "Ошибка ответа");
    return false;
  }
  docker_apply_containers(list, info);
  docker_apply_selection(info, selected, selected_count);

  uint8_t running_ids[kMaxDockerContainers] = {};
  uint8_t running_count = 0;
  const uint8_t scan_count =
      list.count < kMaxDockerSummaries
          ? list.count
          : static_cast<uint8_t>(kMaxDockerSummaries);
  // Aggregate resources over the containers actually shown on the dashboard,
  // not over every container on the host.
  for (uint8_t i = 0; i < info.count && running_count < kMaxDockerContainers;
       ++i) {
    if (std::strcmp(info.containers[i].state, "up") != 0) {
      continue;
    }
    for (uint8_t j = 0; j < scan_count; ++j) {
      if (std::strcmp(list.items[j].name, info.containers[i].name) == 0 &&
          std::strcmp(list.items[j].state, "running") == 0) {
        running_ids[running_count++] = j;
        break;
      }
    }
  }

  DockerSystemInfo system;
  bool system_ok = false;
  {
    HttpRequestOptions info_options = options;
    info_options.max_body = kInfoMaxBody;
    HttpResponse info_response;
    if (http_request(join_url(base_url, "/info"), info_options,
                     info_response) &&
        info_response.status == 200) {
      system_ok = docker_parse_info(info_response.body.c_str(),
                                    info_response.body.length(), system);
    }
  }

  double cpu_sum = 0.0;
  uint64_t mem_sum = 0;
  uint8_t stats_ok_count = 0;
  uint16_t cpu_capacity = system.ncpu;
  if (system_ok) {
    for (uint8_t i = 0; i < running_count; ++i) {
      const DockerContainerSummary& item = list.items[running_ids[i]];
      if (item.id[0] == '\0') continue;
      String path = "/containers/";
      path += item.id;
      path += "/stats?stream=false";

      HttpRequestOptions stats_options = options;
      stats_options.max_body = kStatsMaxBody;
      stats_options.connect_timeout_ms = kStatsTimeoutMs;
      stats_options.read_timeout_ms = kStatsTimeoutMs;

      HttpResponse stats_response;
      DockerStats stats;
      if (!http_request(join_url(base_url, path.c_str()), stats_options,
                        stats_response) ||
          stats_response.status != 200 ||
          !docker_parse_stats(stats_response.body.c_str(),
                              stats_response.body.length(), stats)) {
        continue;
      }

      ++stats_ok_count;
      const uint16_t cpus =
          stats.online_cpus != 0 ? stats.online_cpus : system.ncpu;
      if (stats.online_cpus > cpu_capacity) cpu_capacity = stats.online_cpus;
      const uint64_t cpu_delta =
          stats.cpu_total > stats.pre_cpu_total
              ? stats.cpu_total - stats.pre_cpu_total
              : 0;
      const uint64_t system_delta =
          stats.system_total > stats.pre_system_total
              ? stats.system_total - stats.pre_system_total
              : 0;
      if (system_delta > 0 && cpus > 0) {
        cpu_sum += static_cast<double>(cpu_delta) /
                   static_cast<double>(system_delta) *
                   static_cast<double>(cpus) * 100.0;
      }
      mem_sum += stats.mem_usage;
    }
  }

  if (system_ok && stats_ok_count == running_count) {
    if (cpu_sum < 0.0) cpu_sum = 0.0;
    const uint16_t cores = cpu_capacity == 0 ? 1 : cpu_capacity;
    double cpu_limit = 100.0 * static_cast<double>(cores);
    if (cpu_limit > 65535.0) cpu_limit = 65535.0;
    if (cpu_sum > cpu_limit) cpu_sum = cpu_limit;
    info.cpu_pct = static_cast<uint16_t>(cpu_sum);

    double ram_pct = 0.0;
    if (system.mem_total > 0) {
      ram_pct = static_cast<double>(mem_sum) /
                static_cast<double>(system.mem_total) * 100.0;
    }
    if (ram_pct < 0.0) ram_pct = 0.0;
    if (ram_pct > 100.0) ram_pct = 100.0;
    info.ram_pct = static_cast<uint8_t>(ram_pct);
    info.resources_valid = true;
  } else {
    info.cpu_pct = 0;
    info.ram_pct = 0;
    info.resources_valid = false;
  }

  info.online = true;
  info.updated_uptime_s = millis() / 1000U;
  std::snprintf(info.status, sizeof(info.status), "Подключено");
  set_error(error, error_cap, "");
  return true;
}

}  // namespace tablo
