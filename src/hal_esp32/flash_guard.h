#pragma once

#include <cstddef>

namespace tablo {

/**
 * Serialize flash writers (OTA GitHub, web /update and NVS blob writes).
 * Non-blocking by design: callers that cannot take the guard must defer or
 * reject the operation instead of stalling a UI or network task behind a long
 * OTA download.
 */
bool flash_try_lock();
void flash_unlock();
bool flash_busy();

class FlashGuard {
 public:
  FlashGuard() : locked_(flash_try_lock()) {}
  ~FlashGuard() {
    if (locked_) flash_unlock();
  }
  FlashGuard(const FlashGuard&) = delete;
  FlashGuard& operator=(const FlashGuard&) = delete;

  bool locked() const { return locked_; }

 private:
  bool locked_;
};

}  // namespace tablo
