#include "watchdog.h"

#include <Arduino.h>
#include <esp_system.h>
#include <freertos/FreeRTOS.h>
#include <freertos/task.h>

#include <atomic>

#include "log_ring.h"

namespace tablo {
namespace {
constexpr uint32_t kStallTimeoutMs = 180000;
std::atomic<uint32_t> g_heartbeat[3] = {};
std::atomic<bool> g_started{false};

void watchdog_task(void*) {
  while (true) {
    vTaskDelay(pdMS_TO_TICKS(5000));
    const uint32_t now = millis();
    for (size_t i = 0; i < 3; ++i) {
      const uint32_t beat = g_heartbeat[i].load(std::memory_order_acquire);
      if (beat != 0 && static_cast<uint32_t>(now - beat) > kStallTimeoutMs) {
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
  const uint32_t now = millis();
  g_heartbeat[static_cast<size_t>(WatchdogTask::Main)].store(
      now, std::memory_order_release);
  g_heartbeat[static_cast<size_t>(WatchdogTask::Net)].store(
      0, std::memory_order_release);
  g_heartbeat[static_cast<size_t>(WatchdogTask::Render)].store(
      0, std::memory_order_release);
  if (xTaskCreatePinnedToCore(watchdog_task, "watchdog", 4096, nullptr, 1,
                              nullptr, 0) != pdPASS) {
    LOGE("watchdog: task creation failed");
    g_started.store(false, std::memory_order_release);
  }
}

void watchdog_kick(WatchdogTask task) {
  g_heartbeat[static_cast<size_t>(task)].store(millis(),
                                               std::memory_order_release);
}
}  // namespace tablo
