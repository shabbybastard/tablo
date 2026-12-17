#include "ping.h"

#include "ping/ping_sock.h"
extern "C" {
#include <lwip/netdb.h>
#include <lwip/sockets.h>
}
#include <freertos/FreeRTOS.h>
#include <freertos/queue.h>
#include <freertos/semphr.h>
#include <freertos/task.h>

#include <atomic>
#include <cstdio>
#include <cstring>
#include <mutex>

#include "log_ring.h"

namespace tablo {
namespace {
struct PingState {
  SemaphoreHandle_t done;
  bool success;
  uint32_t time_ms;
};

void on_ping_success(esp_ping_handle_t handle, void* args) {
  auto* state = static_cast<PingState*>(args);
  uint32_t time_ms = 0;
  esp_ping_get_profile(handle, ESP_PING_PROF_TIMEGAP, &time_ms, sizeof(time_ms));
  state->success = true;
  state->time_ms = time_ms;
}

void on_ping_timeout(esp_ping_handle_t, void*) {}

void on_ping_end(esp_ping_handle_t, void* args) {
  auto* state = static_cast<PingState*>(args);
  xSemaphoreGive(state->done);
}

constexpr size_t kDnsSlots = 4;

struct DnsRequest {
  char host[64];
  ip4_addr_t addr;
  SemaphoreHandle_t done = nullptr;
  bool ok = false;
  std::atomic<bool> in_use{false};
  std::atomic<bool> completed{false};
};

DnsRequest s_dns_requests[kDnsSlots];
QueueHandle_t s_dns_queue = nullptr;
std::mutex g_dns_init_mutex;
bool g_dns_ready = false;
std::mutex g_ping_mutex;

void dns_task(void*) {
  while (true) {
    DnsRequest* request = nullptr;
    if (xQueueReceive(s_dns_queue, &request, portMAX_DELAY) != pdTRUE ||
        request == nullptr) {
      continue;
    }
    addrinfo hints = {};
    hints.ai_family = AF_INET;
    hints.ai_socktype = SOCK_STREAM;
    addrinfo* result = nullptr;
    request->ok = false;
    if (getaddrinfo(request->host, nullptr, &hints, &result) == 0 &&
        result != nullptr) {
      const auto* addr =
          reinterpret_cast<const sockaddr_in*>(result->ai_addr);
      request->addr.addr = addr->sin_addr.s_addr;
      request->ok = true;
      freeaddrinfo(result);
    }
    if (request->done != nullptr) {
      xSemaphoreGive(request->done);
    }
    request->completed.store(true, std::memory_order_release);
  }
}

bool ensure_dns_worker() {
  std::lock_guard<std::mutex> lock(g_dns_init_mutex);
  if (g_dns_ready) return true;

  QueueHandle_t queue = xQueueCreate(kDnsSlots, sizeof(DnsRequest*));
  if (queue == nullptr) return false;

  SemaphoreHandle_t semaphores[kDnsSlots] = {};
  for (size_t i = 0; i < kDnsSlots; ++i) {
    semaphores[i] = xSemaphoreCreateBinary();
    if (semaphores[i] == nullptr) {
      for (size_t j = 0; j < i; ++j) vSemaphoreDelete(semaphores[j]);
      vQueueDelete(queue);
      return false;
    }
  }

  // Publish all primitives before the worker can run, and start the task only
  // after every allocation has succeeded. Roll back only on task-creation
  // failure, before any other task can enqueue work.
  s_dns_queue = queue;
  for (size_t i = 0; i < kDnsSlots; ++i) {
    s_dns_requests[i].done = semaphores[i];
    s_dns_requests[i].ok = false;
    s_dns_requests[i].in_use.store(false, std::memory_order_release);
    s_dns_requests[i].completed.store(false, std::memory_order_release);
  }
  if (xTaskCreatePinnedToCore(dns_task, "dns", 4096, nullptr, 1, nullptr,
                              0) != pdPASS) {
    s_dns_queue = nullptr;
    for (size_t i = 0; i < kDnsSlots; ++i) {
      s_dns_requests[i].done = nullptr;
      vSemaphoreDelete(semaphores[i]);
    }
    vQueueDelete(queue);
    return false;
  }
  g_dns_ready = true;
  return true;
}

bool resolve_ipv4(const char* host, ip4_addr_t& out) {
  if (!host || host[0] == '\0') return false;
  if (!ensure_dns_worker()) return false;

  DnsRequest* request = nullptr;
  for (auto& slot : s_dns_requests) {
    if (slot.in_use.load(std::memory_order_acquire) &&
        slot.completed.load(std::memory_order_acquire)) {
      slot.in_use.store(false, std::memory_order_release);
    }
    if (!slot.in_use.exchange(true, std::memory_order_acq_rel)) {
      request = &slot;
      break;
    }
  }
  if (request == nullptr) return false;

  while (xSemaphoreTake(request->done, 0) == pdTRUE) {
  }
  request->completed.store(false, std::memory_order_release);
  const int written =
      std::snprintf(request->host, sizeof(request->host), "%s", host);
  if (written < 0 || written >= static_cast<int>(sizeof(request->host))) {
    request->in_use.store(false, std::memory_order_release);
    return false;
  }
  request->ok = false;
  request->addr = ip4_addr_t{};
  if (xQueueSend(s_dns_queue, &request, pdMS_TO_TICKS(500)) != pdTRUE) {
    request->in_use.store(false, std::memory_order_release);
    return false;
  }

  if (xSemaphoreTake(request->done, pdMS_TO_TICKS(2000)) != pdTRUE) {
    // The worker still owns this slot; it is reclaimed on a later call after
    // completed=true. No heap allocation is leaked.
    return false;
  }
  out = request->addr;
  const bool ok = request->ok;
  request->in_use.store(false, std::memory_order_release);
  return ok;
}
}  // namespace

bool ping_host(const char* host, uint16_t& rtt_ms, uint32_t timeout_ms) {
  rtt_ms = 0;
  if (!host || host[0] == '\0') return false;

  // Serialize the whole ICMP exchange so the single static callback state and
  // semaphore cannot be observed by two callers at once.
  std::lock_guard<std::mutex> lock(g_ping_mutex);
  ip4_addr_t ip = {};
  if (!resolve_ipv4(host, ip)) {
    LOGW("ping: cannot resolve %s", host);
    return false;
  }

  static PingState state;
  static SemaphoreHandle_t done = nullptr;
  if (done == nullptr) {
    done = xSemaphoreCreateBinary();
  }
  if (done == nullptr) return false;
  while (xSemaphoreTake(done, 0) == pdTRUE) {
  }
  state.done = done;
  state.success = false;
  state.time_ms = 0;

  esp_ping_config_t config = ESP_PING_DEFAULT_CONFIG();
  config.target_addr.type = IPADDR_TYPE_V4;
  config.target_addr.u_addr.ip4.addr = ip.addr;
  config.count = 1;
  config.interval_ms = 10;
  config.timeout_ms = timeout_ms;
  config.data_size = 32;

  esp_ping_callbacks_t callbacks = {};
  callbacks.on_ping_success = on_ping_success;
  callbacks.on_ping_timeout = on_ping_timeout;
  callbacks.on_ping_end = on_ping_end;
  callbacks.cb_args = &state;

  esp_ping_handle_t handle = nullptr;
  bool ok = false;
  if (esp_ping_new_session(&config, &callbacks, &handle) == ESP_OK && handle) {
    if (esp_ping_start(handle) == ESP_OK) {
      if (xSemaphoreTake(state.done, pdMS_TO_TICKS(timeout_ms + 1500)) == pdTRUE) {
        ok = state.success;
        if (ok) {
          rtt_ms = static_cast<uint16_t>(state.time_ms > 65535 ? 65535 : state.time_ms);
        }
      }
    }
    esp_ping_stop(handle);
    esp_ping_delete_session(handle);
  }
  return ok;
}

}  // namespace tablo
