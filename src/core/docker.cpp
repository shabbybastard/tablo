#include "docker.h"

#include <cstddef>
#include <cstdint>
#include <cctype>
#include <cstring>
#include <limits>

#include "json.h"

namespace tablo {
namespace {

void copy_text(char* dst, size_t cap, const char* src) {
  if (dst == nullptr || cap == 0) {
    return;
  }
  if (src == nullptr) {
    src = "";
  }
  const size_t len = std::strlen(src);
  const size_t n = (len < cap - 1) ? len : (cap - 1);
  std::memcpy(dst, src, n);
  dst[n] = '\0';
}

uint16_t clamp_uint16(uint64_t value) {
  return value > std::numeric_limits<uint16_t>::max()
             ? std::numeric_limits<uint16_t>::max()
             : static_cast<uint16_t>(value);
}

void copy_container_name(char* dst, size_t cap, const char* source) {
  if (source != nullptr && source[0] == '/') {
    ++source;
  }
  copy_text(dst, cap, source);
}

bool valid_docker_id(const char* id) {
  if (id == nullptr || id[0] == '\0') return false;
  for (const char* p = id; *p != '\0'; ++p) {
    if (std::isxdigit(static_cast<unsigned char>(*p)) == 0) return false;
  }
  return true;
}

}  // namespace

bool docker_parse_containers(const char* json, size_t len,
                             DockerContainerList& out) {
  JsonDoc doc;
  if (!doc.parse(json, len)) {
    return false;
  }

  const int total = doc.array_size("");
  if (total < 0) {
    return false;
  }

  DockerContainerList list;
  const int stored = total > static_cast<int>(kMaxDockerSummaries)
                         ? static_cast<int>(kMaxDockerSummaries)
                         : total;
  uint32_t running = 0;
  for (int i = 0; i < total; ++i) {
    char state[sizeof(DockerContainerSummary::state)] = "";
    if (doc.get_string_at("", i, "State", state, sizeof(state)) &&
        std::strcmp(state, "running") == 0) {
      ++running;
    }
    if (i >= stored) {
      continue;
    }

    DockerContainerSummary& item = list.items[i];
    if (!doc.get_string_at("", i, "Id", item.id, sizeof(item.id)) ||
        !valid_docker_id(item.id)) {
      item.id[0] = '\0';
    }
    doc.get_string_at("", i, "State", item.state, sizeof(item.state));

    char name[sizeof(item.name)] = "";
    if (doc.get_string_element_at("", i, "Names", 0, name, sizeof(name))) {
      copy_container_name(item.name, sizeof(item.name), name);
    }
  }

  list.count = total > static_cast<int>(kMaxDockerSummaries)
                   ? static_cast<uint8_t>(kMaxDockerSummaries)
                   : static_cast<uint8_t>(total);
  list.running = running > std::numeric_limits<uint8_t>::max()
                     ? std::numeric_limits<uint8_t>::max()
                     : static_cast<uint8_t>(running);
  out = list;
  return true;
}

bool docker_parse_info(const char* json, size_t len, DockerSystemInfo& out) {
  JsonDoc doc;
  if (!doc.parse(json, len)) {
    return false;
  }

  uint64_t ncpu = 0;
  uint64_t mem_total = 0;
  if (!doc.get_uint64("NCPU", ncpu) || !doc.get_uint64("MemTotal", mem_total)) {
    return false;
  }

  DockerSystemInfo info;
  info.ncpu = clamp_uint16(ncpu);
  info.mem_total = mem_total;
  out = info;
  return true;
}

bool docker_parse_stats(const char* json, size_t len, DockerStats& out) {
  JsonDoc doc;
  if (!doc.parse(json, len)) {
    return false;
  }

  DockerStats stats;
  if (!doc.get_uint64("cpu_stats.cpu_usage.total_usage", stats.cpu_total)) {
    return false;
  }

  doc.get_uint64("precpu_stats.cpu_usage.total_usage", stats.pre_cpu_total);
  doc.get_uint64("cpu_stats.system_cpu_usage", stats.system_total);
  doc.get_uint64("precpu_stats.system_cpu_usage", stats.pre_system_total);
  doc.get_uint64("memory_stats.usage", stats.mem_usage);

  uint32_t online_cpus = 0;
  if (doc.get_uint("cpu_stats.online_cpus", online_cpus)) {
    stats.online_cpus = clamp_uint16(online_cpus);
  }

  out = stats;
  return true;
}

static void copy_display_state(const char* source, char* dst, size_t cap) {
  if (std::strcmp(source, "running") == 0) {
    copy_text(dst, cap, "up");
  } else if (std::strcmp(source, "restarting") == 0) {
    copy_text(dst, cap, "restart");
  } else if (std::strcmp(source, "paused") == 0) {
    copy_text(dst, cap, "paused");
  } else if (std::strcmp(source, "exited") == 0 ||
             std::strcmp(source, "dead") == 0 ||
             std::strcmp(source, "created") == 0) {
    copy_text(dst, cap, "down");
  } else {
    copy_text(dst, cap, source);
  }
}

void docker_apply_containers(const DockerContainerList& list, DockerInfo& info) {
  const size_t count = list.count < kMaxDockerAvailable
                           ? static_cast<size_t>(list.count)
                           : kMaxDockerAvailable;
  info.available_count = static_cast<uint8_t>(count);
  for (size_t i = 0; i < kMaxDockerAvailable; ++i) {
    DockerContainer& dst = info.available[i];
    dst.name[0] = '\0';
    dst.state[0] = '\0';
    if (i >= count) {
      continue;
    }
    const DockerContainerSummary& src = list.items[i];
    copy_text(dst.name, sizeof(dst.name), src.name);
    copy_display_state(src.state, dst.state, sizeof(dst.state));
  }

  // Until the saved selection is applied, keep the old default behaviour.
  docker_apply_selection(info, nullptr, 0);
  info.running = list.running;
}

void docker_apply_selection(DockerInfo& info, const char* const* names,
                            uint8_t count) {
  const uint8_t selected = count < kMaxDockerSelected
                               ? count
                               : static_cast<uint8_t>(kMaxDockerSelected);
  char temp[kMaxDockerSelected][32] = {};
  for (uint8_t i = 0; i < selected; ++i) {
    copy_text(temp[i], sizeof(temp[i]), names != nullptr ? names[i] : "");
  }
  info.selected_count = selected;
  for (size_t i = 0; i < kMaxDockerSelected; ++i) {
    copy_text(info.selected[i], sizeof(info.selected[i]), temp[i]);
  }

  for (size_t i = 0; i < kMaxDockerContainers; ++i) {
    info.containers[i].name[0] = '\0';
    info.containers[i].state[0] = '\0';
  }

  uint8_t shown = 0;
  const size_t available_count =
      info.available_count < kMaxDockerAvailable
          ? static_cast<size_t>(info.available_count)
          : kMaxDockerAvailable;
  if (selected == 0) {
    const size_t available =
        available_count < kMaxDockerContainers ? available_count
                                               : kMaxDockerContainers;
    for (size_t i = 0; i < available; ++i) {
      info.containers[i] = info.available[i];
    }
    shown = static_cast<uint8_t>(available);
  } else {
    for (uint8_t i = 0; i < selected; ++i) {
      for (size_t j = 0; j < available_count; ++j) {
        if (std::strcmp(info.selected[i], info.available[j].name) == 0) {
          info.containers[shown++] = info.available[j];
          break;
        }
      }
      if (shown >= kMaxDockerContainers) break;
    }
  }
  info.count = shown;
}

}  // namespace tablo
