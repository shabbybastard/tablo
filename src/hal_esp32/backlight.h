#pragma once

#include <cstdint>

namespace tablo {

void backlight_init();
void backlight_set(uint8_t percent);

/** True when the panel backlight is off, including forced GPIO-low state. */
bool backlight_is_off();

/**
 * Force the backlight off before flash writes. If LEDC readback disagrees
 * with the zero-duty write, detach LEDC and drive GPIO low instead of trusting
 * a stale peripheral register.
 */
bool backlight_force_off();

/** Keep the panel off while an OTA/flash operation owns the UI. */
void backlight_hold_off();
void backlight_release_hold();

/** Recompute PWM from the current AppState brightness/display mode. */
void apply_current_backlight();

}  // namespace tablo
