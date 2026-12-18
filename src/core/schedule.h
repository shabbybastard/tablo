#pragma once

#include <cstddef>
#include <cstdint>

namespace tablo {

/** Visual mode selected by the wall-clock schedule or the manual switch. */
enum class DisplayMode : uint8_t {
  Day = 0,
  Evening,
  Night,
};

struct NightSchedule {
  bool enabled = false;
  uint16_t evening_min = 18U * 60U;  // 18:00
  uint16_t night_min = 23U * 60U;    // 23:00
  uint16_t day_min = 7U * 60U;       // 07:00
};

/** True when day < evening < night and all values are valid minutes. */
bool night_schedule_valid(const NightSchedule& schedule);

/**
 * Day/evening/night for a local wall-clock minute. Returns Day when the
 * schedule is disabled, invalid or the clock is not valid yet.
 */
DisplayMode display_mode_for(const NightSchedule& schedule,
                             uint16_t minute_of_day, bool time_valid);

/** Default lowest hardware duty that keeps the panel backlight on. */
constexpr uint8_t kMinBacklightDutyPercent = 14;

/** Clamp a user-facing brightness percentage to 0..100. */
uint8_t clamp_brightness_percent(uint8_t percent);

/** Map 0..100 UI brightness to the panel: 0 = off, 1..100 = min_duty..100. */
uint8_t brightness_to_duty_percent(
    uint8_t percent, uint8_t min_duty = kMinBacklightDutyPercent);

/** Map an old raw duty percentage back to the calibrated 0..100 scale. */
uint8_t duty_to_brightness_percent(uint8_t duty_percent);

/** Effective logical backlight (0..100) for a mode. */
uint8_t brightness_for_mode(uint8_t day_brightness, DisplayMode mode,
                            uint8_t evening_brightness = 48,
                            uint8_t night_brightness = 20);

/** "HH:MM" / "H:MM" parser and formatter (minutes since midnight). */
bool parse_hhmm(const char* text, uint16_t& minutes);
void format_hhmm(uint16_t minutes, char* out, size_t cap);

}  // namespace tablo
