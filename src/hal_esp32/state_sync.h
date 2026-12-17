#pragma once

#include "core/app_state.h"
#include "core/settings.h"

namespace tablo {

/** Clear runtime-only data while keeping the configured identity fields. */
void clear_docker_data(DockerInfo& info);
void clear_transmission_data(TransmissionInfo& info);
void clear_opencode_data(OpenCodeInfo& info);
void copy_docker_selection(const Settings& settings, DockerInfo& info);

/**
 * Apply persisted settings to the runtime service/status fields of AppState.
 * Shared by initial boot (main.cpp) and the net worker's startup sync.
 */
void apply_settings_to_state(const Settings& settings, AppState& state);

}  // namespace tablo
