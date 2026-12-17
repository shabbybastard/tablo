#include "flash_guard.h"

#include <atomic>
#include <mutex>

namespace tablo {
namespace {
std::mutex g_flash_mutex;
std::atomic<bool> g_flash_busy{false};
}  // namespace

bool flash_try_lock() {
  if (!g_flash_mutex.try_lock()) return false;
  g_flash_busy.store(true, std::memory_order_release);
  return true;
}

void flash_unlock() {
  g_flash_busy.store(false, std::memory_order_release);
  g_flash_mutex.unlock();
}

bool flash_busy() { return g_flash_busy.load(std::memory_order_acquire); }

}  // namespace tablo
