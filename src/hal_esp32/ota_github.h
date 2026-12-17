#pragma once

#include "core/app_state.h"
#include "core/parsers.h"
#include "core/settings.h"

namespace tablo {

class NvsSettings;

/** Confirm a PENDING_VERIFY OTA image and flush a deferred NVS migration.
 *  Returns true when no confirmation is pending or the image was confirmed. */
bool ota_confirm_pending(NvsSettings& settings);

/** Fetch and compare the GitHub Pages manifest. Returns true if the check ran. */
bool ota_check_manifest(const Settings& settings, ManifestInfo& manifest, OtaInfo& ota);

/** Download + verify + install. Reboots on success; restores UI on failure. */
bool ota_install(const Settings& settings, const ManifestInfo& manifest,
                 OtaInfo& ota, bool* flash_busy = nullptr);

}  // namespace tablo
