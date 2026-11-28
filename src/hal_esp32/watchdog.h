#pragma once

#include <cstdint>

namespace tablo {

enum class WatchdogTask : uint8_t {
  Main = 0,
  Net,
  Render,
};

/** Start the heartbeat checker once, after boot_guard/setup is ready. */
void watchdog_begin();

/** Mark a task alive. Called from the task loop. */
void watchdog_kick(WatchdogTask task);

}  // namespace tablo
