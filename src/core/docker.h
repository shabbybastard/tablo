#pragma once

#include <cstddef>
#include <cstdint>

#include "core/app_state.h"

namespace tablo {

constexpr size_t kMaxDockerSummaries = 16;

struct DockerContainerSummary {
  char id[65] = "";
  char name[32] = "";
  char state[12] = "";
};

struct DockerContainerList {
  DockerContainerSummary items[kMaxDockerSummaries];
  uint8_t count = 0;
  uint8_t running = 0;
};

/** Parse GET /containers/json. Container names lose the leading slash. */
bool docker_parse_containers(const char* json, size_t len,
                             DockerContainerList& out);

struct DockerSystemInfo {
  uint16_t ncpu = 0;
  uint64_t mem_total = 0;
};

/** Parse GET /info (NCPU + MemTotal). */
bool docker_parse_info(const char* json, size_t len, DockerSystemInfo& out);

struct DockerStats {
  uint64_t cpu_total = 0;
  uint64_t pre_cpu_total = 0;
  uint64_t system_total = 0;
  uint64_t pre_system_total = 0;
  uint16_t online_cpus = 0;
  uint64_t mem_usage = 0;
};

/** Parse GET /containers/{id}/stats?stream=false. */
bool docker_parse_stats(const char* json, size_t len, DockerStats& out);

/** Copy all available summaries and the default first five into the UI state. */
void docker_apply_containers(const DockerContainerList& list,
                             DockerInfo& info);

/**
 * Apply a saved container selection. An empty selection keeps the default
 * first `kMaxDockerContainers`; otherwise only matching names are shown.
 */
void docker_apply_selection(DockerInfo& info, const char* const* names,
                            uint8_t count);

}  // namespace tablo
