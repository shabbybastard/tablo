#pragma once

#include <cstdint>

namespace tablo {

enum class WatchdogTask : uint8_t {
  Main = 0,
  Net,
  Render,
  NetPoll,
};

/** Start the heartbeat checker and the hardware task watchdog once. */
void watchdog_begin();

/** Subscribe the calling FreeRTOS task to the TWDT and mark it alive. */
void watchdog_attach_current(WatchdogTask task);

/** Mark a task alive. Called from the task loop. */
void watchdog_kick(WatchdogTask task);

/** Feed the hardware TWDT for the calling task without touching a slot. */
void watchdog_kick_current();

}  // namespace tablo
