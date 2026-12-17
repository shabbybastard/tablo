#include "watchdog.h"

#include <Arduino.h>
#include <esp_task_wdt.h>
#include <freertos/FreeRTOS.h>
#include <freertos/task.h>

#include <atomic>

#include "log_ring.h"

namespace tablo {
namespace {
// The blocking net-IO worker can spend up to ~70 s in one poll batch (TLS
// connect/handshake/read timeouts on Docker stats + weather). 90 s catches a
// genuine hang while leaving headroom; the TWDT also monitors core 0 idle so a
// tight loop on core 0 cannot hide from it.
constexpr uint32_t kTwdtTimeoutMs = 90000;
// Secondary per-task heartbeat check: same worst-case blocked batch plus a
// wider safety margin; it catches tasks that stay scheduled but stop working.
constexpr uint32_t kStallTimeoutMs = 120000;
constexpr size_t kTaskCount = 4;
std::atomic<uint32_t> g_heartbeat[kTaskCount] = {};
std::atomic<bool> g_active[kTaskCount] = {};
std::atomic<bool> g_started{false};

void watchdog_task(void*) {
  while (true) {
    vTaskDelay(pdMS_TO_TICKS(5000));
    const uint32_t now = millis();
    for (size_t i = 0; i < kTaskCount; ++i) {
      if (!g_active[i].load(std::memory_order_acquire)) continue;
      const uint32_t beat = g_heartbeat[i].load(std::memory_order_acquire);
      if (static_cast<uint32_t>(now - beat) > kStallTimeoutMs) {
        LOGE("watchdog: task %u stalled for %lu ms, rebooting",
             static_cast<unsigned>(i),
             static_cast<unsigned long>(now - beat));
        delay(100);
        esp_restart();
      }
    }
  }
}
}  // namespace

void watchdog_begin() {
  if (g_started.exchange(true, std::memory_order_acq_rel)) return;

  // Monitor core 0 idle as well, so a busy loop at priority >= 1 triggers a
  // panic-reboot instead of starving the scheduler silently.
  const esp_task_wdt_config_t config = {kTwdtTimeoutMs, 1u << 0, true};
  esp_err_t err = esp_task_wdt_reconfigure(&config);
  if (err != ESP_OK) {
    err = esp_task_wdt_init(&config);
  }
  if (err != ESP_OK) {
    LOGE("watchdog: TWDT init/reconfigure failed (%d)", static_cast<int>(err));
  }

  // Initialize all heartbeats with the current monotonic time before tasks
  // start; inactive tasks are only armed by watchdog_attach_current().
  const uint32_t now = millis();
  for (size_t i = 0; i < kTaskCount; ++i) {
    g_heartbeat[i].store(now, std::memory_order_release);
    g_active[i].store(false, std::memory_order_release);
  }
  const size_t main_index = static_cast<size_t>(WatchdogTask::Main);
  g_active[main_index].store(true, std::memory_order_release);
  if (esp_task_wdt_add(nullptr) != ESP_OK) {
    LOGW("watchdog: main loop task already subscribed or TWDT unavailable");
  }

  if (xTaskCreatePinnedToCore(watchdog_task, "watchdog", 4096, nullptr, 1,
                              nullptr, 0) != pdPASS) {
    LOGE("watchdog: task creation failed");
    g_started.store(false, std::memory_order_release);
  }
}

void watchdog_attach_current(WatchdogTask task) {
  const size_t index = static_cast<size_t>(task);
  if (index >= kTaskCount) return;
  const esp_err_t err = esp_task_wdt_add(nullptr);
  if (err != ESP_OK) {
    LOGW("watchdog: task %u already subscribed or TWDT unavailable (%d)",
         static_cast<unsigned>(index), static_cast<int>(err));
  }
  g_heartbeat[index].store(millis(), std::memory_order_release);
  g_active[index].store(true, std::memory_order_release);
}

void watchdog_kick(WatchdogTask task) {
  const size_t index = static_cast<size_t>(task);
  if (index >= kTaskCount) return;
  g_heartbeat[index].store(millis(), std::memory_order_release);
  // esp_task_wdt_reset() feeds the task watchdog on behalf of the calling
  // task; callers only kick their own task slot.
  esp_task_wdt_reset();
}

void watchdog_kick_current() { esp_task_wdt_reset(); }
}  // namespace tablo
