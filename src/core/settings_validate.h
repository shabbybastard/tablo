#pragma once

#include <cstddef>

#include "core/settings.h"

namespace tablo {

/** True when the device still needs the initial Wi-Fi/admin setup. */
bool settings_need_setup(const Settings& settings);

/** True for an http:// or https:// URL with a non-empty authority/host. */
bool settings_valid_url(const char* url);

/** Replace URL userinfo (if present) with *** for on-device display. */
void redact_url_for_display(const char* url, char* out, size_t cap);

/**
 * Clamp/enforce invariants on settings loaded from an untrusted source
 * (NVS blob, legacy keys, SD/JSON). Guarantees NUL-terminated strings,
 * docker_selected_count <= 5 and safe numeric ranges. Returns true when
 * anything was changed.
 */
bool settings_sanitize(Settings& settings);

/** True when every bool in Settings has a valid 0/1 object representation. */
bool settings_bool_fields_valid(const Settings& settings);

/**
 * Validate dashboard rotation and external-service settings. On failure
 * writes a human-readable message into `error`.
 */
bool settings_validate_external(const Settings& settings, char* error,
                                size_t error_cap);

}  // namespace tablo
