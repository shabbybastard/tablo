#pragma once

#include <cstdint>

namespace tablo {

/** Set PWM frequency (100..20000 Hz) and minimum duty (1..100%) before init
 * or at runtime. Returns false if a live frequency change failed; the old
 * frequency/minimum duty then stay active. */
bool backlight_configure(uint16_t pwm_hz, uint8_t min_duty_percent);

void backlight_init();
/** Set logical brightness 0..100; 0 is off, 1..100 maps min_duty..100%. */
void backlight_set(uint8_t percent);
/** Set hardware duty percent 0..100 directly (rescue fallback display). */
void backlight_set_duty_percent(uint8_t duty_percent);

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
