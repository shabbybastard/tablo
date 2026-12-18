#include "backlight.h"

#include <Arduino.h>

#include <mutex>

#include "board_pins.h"
#include "core/schedule.h"
#include "core/state_store.h"

namespace tablo {
namespace {

bool s_attached = false;
bool s_forced_off = false;
bool s_flash_hold = false;
uint16_t s_pwm_hz = board::LCD_BACKLIGHT_HZ;
uint8_t s_min_duty = kMinBacklightDutyPercent;
std::mutex s_mutex;
std::mutex s_apply_mutex;

constexpr uint32_t kMaxDuty = (1u << board::LCD_BACKLIGHT_BITS) - 1u;  // 1023

uint32_t duty_percent_to_raw(uint8_t duty_percent) {
  if (duty_percent > 100) {
    duty_percent = 100;
  }
  return static_cast<uint32_t>(duty_percent) * kMaxDuty / 100u;
}

/** s_mutex must be held and the LEDC channel attached. */
void write_duty_percent_locked(uint8_t duty_percent) {
  if (s_flash_hold) {
    // Another task holds the panel dark for a flash write; do not wake it.
    return;
  }
  s_forced_off = false;
  ledcWrite(board::LCD_BACKLIGHT, duty_percent_to_raw(duty_percent));
}

}  // namespace

bool backlight_configure(uint16_t pwm_hz, uint8_t min_duty_percent) {
  if (pwm_hz < 100) pwm_hz = 100;
  if (pwm_hz > 20000) pwm_hz = 20000;
  if (min_duty_percent < 1) min_duty_percent = 1;
  if (min_duty_percent > 100) min_duty_percent = 100;

  std::lock_guard<std::mutex> lock(s_mutex);
  if (pwm_hz != s_pwm_hz) {
    if (s_attached) {
      const uint32_t duty = ledcRead(board::LCD_BACKLIGHT);
      if (ledcChangeFrequency(board::LCD_BACKLIGHT, pwm_hz,
                              board::LCD_BACKLIGHT_BITS) == 0) {
        Serial.printf("[backlight] frequency change to %u Hz failed\n",
                      static_cast<unsigned>(pwm_hz));
        return false;
      }
      // ledc_timer_config() resets the timer; restore the current duty.
      ledcWrite(board::LCD_BACKLIGHT, duty);
      Serial.printf("[backlight] PWM frequency %u Hz\n",
                    static_cast<unsigned>(pwm_hz));
    }
    s_pwm_hz = pwm_hz;
  }
  s_min_duty = min_duty_percent;
  return true;
}

void backlight_init() {
  if (s_attached) return;
  s_attached = ledcAttach(board::LCD_BACKLIGHT, s_pwm_hz,
                          board::LCD_BACKLIGHT_BITS);
  if (!s_attached) {
    Serial.printf("[backlight] ledcAttach failed on GPIO%d\n",
                  board::LCD_BACKLIGHT);
    return;
  }

  s_forced_off = false;
  ledcWrite(board::LCD_BACKLIGHT, 0);  // Keep the panel dark until asked.
  Serial.printf("[backlight] PWM on GPIO%d, %u Hz, %d-bit, min duty %u%%\n",
                board::LCD_BACKLIGHT, static_cast<unsigned>(s_pwm_hz),
                board::LCD_BACKLIGHT_BITS,
                static_cast<unsigned>(s_min_duty));
}

void backlight_set(uint8_t percent) {
  std::lock_guard<std::mutex> lock(s_mutex);
  if (!s_attached) {
    backlight_init();
    if (!s_attached) {
      return;
    }
  }
  // Logical 0 % is fully off; 1..100 maps to the configured minimum duty.
  const uint8_t duty_percent =
      brightness_to_duty_percent(percent, s_min_duty);
  write_duty_percent_locked(duty_percent);
}

void backlight_set_duty_percent(uint8_t duty_percent) {
  std::lock_guard<std::mutex> lock(s_mutex);
  if (!s_attached) {
    backlight_init();
    if (!s_attached) {
      return;
    }
  }
  write_duty_percent_locked(duty_percent);
}

void backlight_hold_off() {
  std::lock_guard<std::mutex> lock(s_mutex);
  s_flash_hold = true;
  if (s_attached) ledcWrite(board::LCD_BACKLIGHT, 0);
}

void backlight_release_hold() {
  std::lock_guard<std::mutex> lock(s_mutex);
  s_flash_hold = false;
}

bool backlight_is_off() {
  std::lock_guard<std::mutex> lock(s_mutex);
  if (s_forced_off || s_flash_hold) return true;
  if (!s_attached) return false;
  return ledcRead(board::LCD_BACKLIGHT) == 0;
}

bool backlight_force_off() {
  std::lock_guard<std::mutex> lock(s_mutex);
  s_flash_hold = true;
  if (s_attached) {
    ledcWrite(board::LCD_BACKLIGHT, 0);
    for (int i = 0; i < 5; ++i) {
      if (ledcRead(board::LCD_BACKLIGHT) == 0) {
        s_forced_off = true;
        return true;
      }
      delay(1);
    }

    const uint32_t stale_duty = ledcRead(board::LCD_BACKLIGHT);
    Serial.printf("[backlight] LEDC readback=%u, forcing GPIO%d low\n",
                  static_cast<unsigned>(stale_duty),
                  board::LCD_BACKLIGHT);
    if (!ledcDetach(board::LCD_BACKLIGHT)) {
      Serial.printf("[backlight] ledcDetach failed on GPIO%d\n",
                    board::LCD_BACKLIGHT);
      return false;
    }
    s_attached = false;
  }

  // GPIO drive is authoritative for flash safety and does not depend on a
  // possibly stale LEDC duty register. backlight_set() reattaches PWM later.
  pinMode(board::LCD_BACKLIGHT, OUTPUT);
  digitalWrite(board::LCD_BACKLIGHT, LOW);
  s_forced_off = true;
  return true;
}

void apply_current_backlight() {
  std::lock_guard<std::mutex> lock(s_apply_mutex);
  const AppState state = g_state.snapshot();
  const uint8_t logical =
      brightness_for_mode(state.brightness, state.display_mode,
                          state.evening_brightness, state.night_brightness);
  backlight_set(logical);
}

}  // namespace tablo
