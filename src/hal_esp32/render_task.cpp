#include "render.h"

#include <Arduino.h>
#include <freertos/semphr.h>
#include <lvgl.h>

#include <atomic>
#include <mutex>

#include "core/state_store.h"
#include "log_ring.h"
#include "ui/ui.h"
#include "watchdog.h"

namespace tablo {
namespace {
std::atomic<bool> g_render_paused{false};
std::atomic<bool> g_render_started{false};
std::mutex g_pause_mutex;
int g_render_pause_depth = 0;  // guarded by g_pause_mutex
SemaphoreHandle_t g_render_ack = nullptr;
}  // namespace

bool render_pause() {
  if (!g_render_started.load(std::memory_order_acquire)) {
    return true;  // no LVGL task exists (display init failed)
  }
  // Serialize all owners: a second caller waits until the first pause has
  // been acknowledged by the render task, then joins the same paused state.
  std::lock_guard<std::mutex> lock(g_pause_mutex);
  if (g_render_pause_depth > 0) {
    ++g_render_pause_depth;
    return true;
  }
  if (g_render_ack == nullptr) {
    return false;
  }

  // Drain a stale acknowledgement before announcing the new pause request.
  while (xSemaphoreTake(g_render_ack, 0) == pdTRUE) {
  }
  g_render_paused.store(true, std::memory_order_release);
  if (xSemaphoreTake(g_render_ack, pdMS_TO_TICKS(1000)) != pdTRUE) {
    LOGE("render: pause ack timeout, refusing flash operation");
    g_render_paused.store(false, std::memory_order_release);
    return false;
  }
  g_render_pause_depth = 1;
  return true;
}

void render_resume() {
  if (!g_render_started.load(std::memory_order_acquire)) return;
  std::lock_guard<std::mutex> lock(g_pause_mutex);
  if (g_render_pause_depth <= 0) return;
  --g_render_pause_depth;
  if (g_render_pause_depth == 0) {
    g_render_paused.store(false, std::memory_order_release);
  }
}

namespace {
void render_task(void*) {
  watchdog_attach_current(WatchdogTask::Render);
  uint32_t last_ui = 0;
  uint32_t last_stack_log = 0;
  while (true) {
    watchdog_kick(WatchdogTask::Render);
    if (g_render_paused.load(std::memory_order_acquire)) {
      xSemaphoreGive(g_render_ack);
      vTaskDelay(pdMS_TO_TICKS(20));
      continue;
    }
    lv_timer_handler();
    if (millis() - last_ui > 200) {
      last_ui = millis();
      ui_update(g_state.snapshot());
    }
    if (millis() - last_stack_log > 60000U) {
      last_stack_log = millis();
      LOGI("render: stack free %u",
           static_cast<unsigned>(uxTaskGetStackHighWaterMark(nullptr)));
    }
    // 2 ms keeps the 24 ms LVGL refresh timer from being quantized to 25 ms.
    vTaskDelay(pdMS_TO_TICKS(2));
  }
}
}  // namespace

void render_task_start() {
  if (g_render_ack == nullptr) {
    g_render_ack = xSemaphoreCreateBinary();
  }
  if (g_render_ack == nullptr) {
    LOGE("render: cannot create pause semaphore, task not started");
    return;
  }
  g_render_started.store(true, std::memory_order_release);
  // AppState grew with the two dashboards and external-service data; keep
  // enough headroom for the snapshot copy plus LVGL's call stack.
  if (xTaskCreatePinnedToCore(render_task, "lvgl", 16384, nullptr, 2, nullptr,
                              1) != pdPASS) {
    g_render_started.store(false, std::memory_order_release);
    LOGE("render: task creation failed");
  }
}

}  // namespace tablo
