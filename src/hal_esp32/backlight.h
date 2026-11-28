#pragma once

#include <cstdint>

namespace tablo {

void backlight_init();
void backlight_set(uint8_t percent);

/** True when PWM is attached and the panel backlight is fully off. */
bool backlight_is_off();

/** Recompute PWM from the current AppState brightness/display mode. */
void apply_current_backlight();

}  // namespace tablo
