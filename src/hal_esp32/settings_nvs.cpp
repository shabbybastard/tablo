#include "settings_nvs.h"

#include <Arduino.h>

#include <cstddef>
#include <cstdio>
#include <cstring>

#include "flash_guard.h"
#include "log_ring.h"

#include "core/app_state.h"
#include "core/settings_validate.h"

namespace tablo {
namespace {
constexpr const char* kNamespace = "tablo";
constexpr const char* kBlobKey = "settings";
constexpr uint32_t kBlobMagic = 0x54424C53u;  // "TBLS"
constexpr uint16_t kBlobVersion = 6;
// Layout from the first public release: used only to migrate existing devices.
constexpr uint16_t kSettingsV1Size = 766;
constexpr size_t kBlobV1Size = 780;
// Version 2 added date_format and weather_enabled. The old struct was padded
// to 784 bytes on the 4-byte blob alignment, so the two tail-padding bytes
// overlap the first new fields when a v2 blob is read into the new struct.
constexpr uint16_t kSettingsV2Size = 768;
constexpr size_t kBlobV2Size = 784;
// Version 3 appended the purifier fields. Version 4 appended dashboard
// rotation, external services, the Docker container selection, per-mode
// backlight levels and the brightness-scale marker.
// All older prefixes must stay byte-identical. Any future version must append
// fields only and add explicit sizeof/offsetof asserts for the previous layout
// before bumping kBlobVersion; changing existing field order/alignment would
// break reading stored v1-v6 blobs.
constexpr uint16_t kSettingsV3Size = 818;
constexpr size_t kBlobV3Size = 832;
// Version 4 is the 1.1.x settings layout (rotation, external services,
// Docker selection, per-mode brightness). Version 5 keeps the v4 prefix
// byte-identical and appends note_enabled plus the sixth Docker selection
// slot after the v4 fields. Version 6 appends the backlight PWM frequency and
// minimum duty after the v5 fields.
constexpr uint16_t kSettingsV4Size = 1608;
constexpr size_t kBlobV4Size = 1624;
constexpr uint16_t kSettingsV5Size = 1642;
constexpr size_t kBlobV5Size = 1656;
constexpr uint16_t kSettingsV6Size = 1646;
constexpr size_t kBlobV6Size = 1660;
static_assert(offsetof(Settings, date_format) == kSettingsV1Size,
              "new Settings fields must be appended after the v1 layout");
static_assert(offsetof(Settings, purifier_enabled) == kSettingsV2Size,
              "new Settings fields must be appended after the v2 layout");
static_assert(offsetof(Settings, rotation_enabled) == kSettingsV3Size,
              "new Settings fields must be appended after the v3 layout");
static_assert(offsetof(Settings, note_enabled) == kSettingsV4Size,
              "new Settings fields must be appended after the v4 layout");
static_assert(offsetof(Settings, docker_selected_extra) ==
                  kSettingsV4Size + 1,
              "v5 Docker slot must be appended after note_enabled");
static_assert(offsetof(Settings, backlight_pwm_hz) == kSettingsV5Size,
              "v6 backlight PWM must be appended after the v5 layout");
static_assert(offsetof(Settings, backlight_min_duty) ==
                  kSettingsV5Size + 2,
              "v6 minimum duty must follow the PWM frequency");
static_assert(sizeof(Settings) == kSettingsV6Size,
              "v6 Settings layout changed");

struct SettingsBlob {
  uint32_t magic;
  uint16_t version;
  uint16_t size;
  uint32_t sd_hash;
  bool sd_hash_valid;
  Settings settings;
};

static_assert(offsetof(SettingsBlob, settings) + kSettingsV1Size == kBlobV1Size,
              "v1 blob layout changed");
static_assert(offsetof(SettingsBlob, settings) + kSettingsV2Size <= kBlobV2Size &&
                  kBlobV2Size - (offsetof(SettingsBlob, settings) +
                                 kSettingsV2Size) <
                      4,
              "v2 blob layout changed");
static_assert(offsetof(SettingsBlob, settings) + kSettingsV3Size == kBlobV3Size,
              "v3 blob layout changed");
static_assert(sizeof(SettingsBlob) == kBlobV6Size,
              "v6 blob layout changed");

// Earlier v4 build before evening/night brightness was appended. Its
// Settings size is aligned to sizeof(Settings), so it is one byte larger than
// offsetof(Settings, evening_brightness).
constexpr uint16_t kSettingsV4PreModesSize =
    (offsetof(Settings, evening_brightness) + alignof(Settings) - 1U) &
    ~(static_cast<size_t>(alignof(Settings)) - 1U);
constexpr size_t kBlobV4PreModesSize =
    (offsetof(SettingsBlob, settings) + kSettingsV4PreModesSize +
     alignof(SettingsBlob) - 1U) &
    ~(static_cast<size_t>(alignof(SettingsBlob)) - 1U);
static_assert(kSettingsV4PreModesSize < sizeof(Settings),
              "pre-modes v4 must be smaller than the current Settings");
static_assert(kBlobV4PreModesSize < sizeof(SettingsBlob),
              "pre-modes v4 blob must be smaller than the current one");

// Loading dispatches on getBytesLength() alone because Preferences::getBytes
// rejects a smaller destination buffer. Keep every version's blob size unique
// so a future layout change cannot silently alias two variants.
constexpr bool unique_blob_sizes() {
  constexpr size_t sizes[] = {kBlobV1Size,   kBlobV2Size,
                              kBlobV3Size,   kBlobV4PreModesSize,
                              kBlobV4Size,   kBlobV5Size,
                              kBlobV6Size};
  for (size_t i = 0; i < sizeof(sizes) / sizeof(sizes[0]); ++i) {
    for (size_t j = i + 1; j < sizeof(sizes) / sizeof(sizes[0]); ++j) {
      if (sizes[i] == sizes[j]) return false;
    }
  }
  return true;
}
static_assert(unique_blob_sizes(),
              "NVS blob sizes must be unique for length-based dispatch");

// Exact binary layouts of historical NVS blobs. The legacy prefix is copied as
// raw bytes into a default-initialized current Settings, then the version
// fixups below reset/translate fields added in later versions.
template <size_t LegacySettingsBytes>
struct LegacySettingsBlob {
  uint32_t magic;
  uint16_t version;
  uint16_t size;
  uint32_t sd_hash;
  bool sd_hash_valid;
  uint8_t padding;
  uint8_t settings[LegacySettingsBytes];
};

using SettingsBlobV1 = LegacySettingsBlob<kSettingsV1Size>;
using SettingsBlobV2 = LegacySettingsBlob<kSettingsV2Size>;
using SettingsBlobV3 = LegacySettingsBlob<kSettingsV3Size>;
using SettingsBlobV4 = LegacySettingsBlob<kSettingsV4Size>;
using SettingsBlobV4PreModes = LegacySettingsBlob<kSettingsV4PreModesSize>;
using SettingsBlobV5 = LegacySettingsBlob<kSettingsV5Size>;
static_assert(sizeof(SettingsBlobV1) == kBlobV1Size, "v1 blob size changed");
static_assert(sizeof(SettingsBlobV2) == kBlobV2Size, "v2 blob size changed");
static_assert(sizeof(SettingsBlobV3) == kBlobV3Size, "v3 blob size changed");
static_assert(sizeof(SettingsBlobV4) == kBlobV4Size, "v4 blob size changed");
static_assert(sizeof(SettingsBlobV4PreModes) == kBlobV4PreModesSize,
              "pre-modes v4 blob size changed");
static_assert(sizeof(SettingsBlobV5) == kBlobV5Size, "v5 blob size changed");
static_assert(offsetof(SettingsBlobV1, settings) ==
                  offsetof(SettingsBlob, settings) &&
              offsetof(SettingsBlobV2, settings) ==
                  offsetof(SettingsBlob, settings) &&
              offsetof(SettingsBlobV3, settings) ==
                  offsetof(SettingsBlob, settings) &&
              offsetof(SettingsBlobV4, settings) ==
                  offsetof(SettingsBlob, settings) &&
              offsetof(SettingsBlobV4PreModes, settings) ==
                  offsetof(SettingsBlob, settings) &&
              offsetof(SettingsBlobV5, settings) ==
                  offsetof(SettingsBlob, settings),
              "legacy blob settings offsets changed");

void reset_post_v3_fields(Settings& settings) {
  const Settings defaults{};
  settings.rotation_enabled = defaults.rotation_enabled;
  settings.rotation_interval_s = defaults.rotation_interval_s;
  settings.purifier_interval_s = defaults.purifier_interval_s;
  settings.docker_enabled = defaults.docker_enabled;
  settings.docker_url[0] = '\0';
  settings.docker_token[0] = '\0';
  settings.docker_interval_s = defaults.docker_interval_s;
  settings.transmission_enabled = defaults.transmission_enabled;
  settings.transmission_url[0] = '\0';
  settings.transmission_user[0] = '\0';
  settings.transmission_password[0] = '\0';
  settings.transmission_interval_s = defaults.transmission_interval_s;
  settings.opencode_enabled = defaults.opencode_enabled;
  settings.opencode_url[0] = '\0';
  settings.opencode_token[0] = '\0';
  settings.opencode_interval_s = defaults.opencode_interval_s;
  settings.docker_selected_count = 0;
  for (size_t i = 0; i < kMaxDockerSelected; ++i) {
    char* slot = docker_selected_at(settings, i);
    if (slot != nullptr) slot[0] = '\0';
  }
  settings.evening_brightness = defaults.evening_brightness;
  settings.night_brightness = defaults.night_brightness;
  // The v1-v3 `brightness` value was a raw duty percentage; translate it to
  // the calibrated 0..100 scale. Evening/night did not exist and use the new
  // defaults directly.
  settings.brightness = duty_to_brightness_percent(settings.brightness);
  settings.brightness_scale = 2;
  settings.note_enabled = defaults.note_enabled;
  settings.backlight_pwm_hz = defaults.backlight_pwm_hz;
  settings.backlight_min_duty = defaults.backlight_min_duty;
}

/** Translate old raw-duty brightness and clamp the calibrated 0..100 scale. */
bool normalize_brightness(Settings& settings) {
  bool changed = false;
  if (settings.brightness_scale < 2) {
    settings.brightness = duty_to_brightness_percent(settings.brightness);
    settings.evening_brightness =
        duty_to_brightness_percent(settings.evening_brightness);
    settings.night_brightness =
        duty_to_brightness_percent(settings.night_brightness);
    settings.brightness_scale = 2;
    changed = true;
  }
  const auto apply = [&](uint8_t& value) {
    const uint8_t next = clamp_brightness_percent(value);
    if (next != value) {
      value = next;
      changed = true;
    }
  };
  apply(settings.brightness);
  apply(settings.evening_brightness);
  apply(settings.night_brightness);
  return changed;
}

void copy_str(char* dst, size_t cap, const String& value) {
  if (cap == 0) return;
  std::strncpy(dst, value.c_str(), cap - 1);
  dst[cap - 1] = '\0';
}

/** Copy a non-null string and report whether the stored value changed. */
bool copy_changed(char* dst, size_t cap, const char* value) {
  if (dst == nullptr || cap == 0 || value == nullptr) return false;
  if (std::strncmp(dst, value, cap) == 0) return false;
  std::strncpy(dst, value, cap - 1);
  dst[cap - 1] = '\0';
  return true;
}

void read_str(Preferences& prefs, const char* key, char* dst, size_t cap) {
  if (!prefs.isKey(key)) return;
  copy_str(dst, cap, prefs.getString(key, dst));
}

bool raw_bool_valid(const bool& value) {
  unsigned char raw = 0;
  std::memcpy(&raw, &value, sizeof(raw));
  return raw <= 1;
}

template <size_t LegacySettingsBytes, size_t ExpectedBlobSize>
bool read_blob_variant(Preferences& prefs, uint16_t expected_version,
                       uint16_t expected_settings_size, Settings& out_settings,
                       uint32_t& sd_hash, bool& sd_hash_valid,
                       bool& migrated) {
  using Blob = LegacySettingsBlob<LegacySettingsBytes>;
  static_assert(sizeof(Blob) == ExpectedBlobSize,
                "legacy blob template size mismatch");
  Blob blob{};
  if (prefs.getBytes(kBlobKey, &blob, sizeof(blob)) != sizeof(blob) ||
      blob.magic != kBlobMagic || blob.version != expected_version ||
      blob.size != expected_settings_size) {
    return false;
  }
  Settings restored{};
  std::memcpy(&restored, blob.settings, LegacySettingsBytes);
  out_settings = restored;
  if (raw_bool_valid(blob.sd_hash_valid)) {
    sd_hash = blob.sd_hash;
    sd_hash_valid = blob.sd_hash_valid;
  } else {
    LOGW("nvs: invalid sd_hash_valid flag, clearing SD state");
    sd_hash = 0;
    sd_hash_valid = false;
    migrated = true;
  }
  return true;
}

bool text_present(const char* text, size_t cap) {
  for (size_t i = 0; i < cap; ++i) {
    if (text[i] != '\0') return true;
  }
  return false;
}

void remove_legacy_keys(Preferences& prefs) {
  static const char* const keys[] = {
      "wifi_ssid", "wifi_pass", "adm_user", "adm_pass", "tz",
      "wx_lat",    "wx_lon",   "ping_gw", "ping_vps", "ping_dns",
      "ota_url",   "note",     "bright",  "night",    "auto_ota",
  };
  for (const char* key : keys) {
    if (prefs.isKey(key)) prefs.remove(key);
  }
}
}  // namespace

bool NvsSettings::begin(bool defer_migration_write) {
  std::lock_guard<std::mutex> lock(mutex_);
  settings_ = default_settings();
  if (!prefs_.begin(kNamespace, false)) {
    return false;
  }
  load_locked();
  ready_ = true;
  if (migrated_) {
    if (defer_migration_write) {
      migration_deferred_ = true;
      dirty_ = true;
      dirty_since_ = millis();
      LOGI("nvs: settings migration to v%u deferred until OTA image confirmation",
           kBlobVersion);
    } else if (write_blob_locked() == SaveStatus::Ok) {
      migrated_ = false;
      remove_legacy_keys(prefs_);
      LOGI("nvs: settings blob migrated to v%u", kBlobVersion);
    } else {
      dirty_ = true;
      dirty_since_ = millis();
      LOGE("nvs: settings blob migration write failed");
    }
  }
  LOGI("nvs: namespace '%s' ready", kNamespace);
  return true;
}

bool NvsSettings::confirm_migration() {
  std::lock_guard<std::mutex> lock(mutex_);
  if (!migration_deferred_) return true;
  migration_deferred_ = false;
  const SaveStatus write = write_blob_locked();
  if (write != SaveStatus::Ok) {
    migration_deferred_ = true;
    dirty_ = true;
    dirty_since_ = millis();
    if (write != SaveStatus::FlashBusy) {
      LOGE("nvs: deferred migration write failed; will retry");
    }
    return false;
  }
  migrated_ = false;
  dirty_ = false;
  remove_legacy_keys(prefs_);
  LOGI("nvs: settings blob migrated to v%u", kBlobVersion);
  return true;
}

void NvsSettings::load_locked() {
  const bool blob_present = prefs_.isKey(kBlobKey);
  bool blob_loaded = false;

  if (blob_present) {
    const size_t blob_length = prefs_.getBytesLength(kBlobKey);
    // Preferences::getBytes() fails when the destination is smaller than the
    // stored blob, so dispatch on the stored length and let each variant read
    // the exact matching size (verifying magic/version/size itself).
    if (blob_length == sizeof(SettingsBlob)) {
      blob_loaded = read_blob_variant<sizeof(Settings), sizeof(SettingsBlob)>(
          prefs_, kBlobVersion, sizeof(Settings), settings_, sd_hash_,
          sd_hash_valid_, migrated_);
      if (blob_loaded) {
        // V4 written before the scale marker used tail padding for this
        // byte. Any value other than 2 means raw duty must be converted.
        if (settings_.brightness_scale != 2) {
          settings_.brightness_scale = 1;
        }
      }
    } else if (blob_length == kBlobV5Size) {
      blob_loaded = read_blob_variant<kSettingsV5Size, kBlobV5Size>(
          prefs_, 5, kSettingsV5Size, settings_, sd_hash_, sd_hash_valid_,
          migrated_);
      if (blob_loaded) {
        const Settings defaults{};
        settings_.backlight_pwm_hz = defaults.backlight_pwm_hz;
        settings_.backlight_min_duty = defaults.backlight_min_duty;
        migrated_ = true;
      }
    } else if (blob_length == kBlobV4Size) {
      blob_loaded = read_blob_variant<kSettingsV4Size, kBlobV4Size>(
          prefs_, 4, kSettingsV4Size, settings_, sd_hash_, sd_hash_valid_,
          migrated_);
      if (blob_loaded) {
        // The v4 blob has no layout byte; its tail padding is not data.
        settings_.note_enabled = Settings{}.note_enabled;
        if (settings_.brightness_scale != 2) {
          settings_.brightness_scale = 1;
        }
        migrated_ = true;
      }
    } else if (blob_length == kBlobV4PreModesSize) {
      blob_loaded =
          read_blob_variant<kSettingsV4PreModesSize, kBlobV4PreModesSize>(
              prefs_, 4, kSettingsV4PreModesSize, settings_, sd_hash_,
              sd_hash_valid_, migrated_);
      if (blob_loaded) {
        const Settings defaults{};
        settings_.evening_brightness = defaults.evening_brightness;
        settings_.night_brightness = defaults.night_brightness;
        settings_.brightness =
            duty_to_brightness_percent(settings_.brightness);
        settings_.brightness_scale = 2;
        settings_.note_enabled = defaults.note_enabled;
        migrated_ = true;
      }
    } else if (blob_length == kBlobV3Size) {
      blob_loaded = read_blob_variant<kSettingsV3Size, kBlobV3Size>(
          prefs_, 3, kSettingsV3Size, settings_, sd_hash_, sd_hash_valid_,
          migrated_);
      if (blob_loaded) {
        reset_post_v3_fields(settings_);
        migrated_ = true;
      }
    } else if (blob_length == kBlobV2Size) {
      blob_loaded = read_blob_variant<kSettingsV2Size, kBlobV2Size>(
          prefs_, 2, kSettingsV2Size, settings_, sd_hash_, sd_hash_valid_,
          migrated_);
      if (blob_loaded) {
        // The two tail-padding bytes of the old blob landed in the first
        // new fields; make sure they are not interpreted as configuration.
        settings_.purifier_enabled = false;
        settings_.purifier_ip[0] = '\0';
        settings_.purifier_token[0] = '\0';
        reset_post_v3_fields(settings_);
        migrated_ = true;
      }
    } else if (blob_length == kBlobV1Size) {
      blob_loaded = read_blob_variant<kSettingsV1Size, kBlobV1Size>(
          prefs_, 1, kSettingsV1Size, settings_, sd_hash_, sd_hash_valid_,
          migrated_);
      if (blob_loaded) {
        settings_.date_format = DateFormat::DayMonthWeekday;
        settings_.weather_enabled = true;
        settings_.purifier_enabled = false;
        settings_.purifier_ip[0] = '\0';
        settings_.purifier_token[0] = '\0';
        reset_post_v3_fields(settings_);
        migrated_ = true;
      }
    }
  }

  if (!blob_loaded) {
    if (!blob_present) {
      // Upgrade path from firmware that stored every setting under its own key.
      load_legacy_locked();
      sd_hash_valid_ = prefs_.getBool("sd_cfg_valid", false);
      sd_hash_ = prefs_.getUInt("sd_cfg_hash", 0);
    } else {
      // A corrupt blob must not resurrect stale legacy credentials.
      LOGW("nvs: settings blob is invalid, keeping compiled defaults");
      sd_hash_valid_ = false;
      sd_hash_ = 0;
    }
  }

  if (!settings_bool_fields_valid(settings_)) {
    LOGW("nvs: invalid bool representation, using compiled defaults");
    settings_ = default_settings();
    sd_hash_ = 0;
    sd_hash_valid_ = false;
    migrated_ = true;
  }
  if (normalize_brightness(settings_)) {
    migrated_ = true;
  }
  if (settings_sanitize(settings_)) {
    LOGW("nvs: settings were clamped to safe ranges");
    migrated_ = true;
  }
}

void NvsSettings::load_legacy_locked() {
  read_str(prefs_, "wifi_ssid", settings_.wifi_ssid, sizeof(settings_.wifi_ssid));
  read_str(prefs_, "wifi_pass", settings_.wifi_password, sizeof(settings_.wifi_password));
  read_str(prefs_, "adm_user", settings_.admin_user, sizeof(settings_.admin_user));
  read_str(prefs_, "adm_pass", settings_.admin_password, sizeof(settings_.admin_password));
  read_str(prefs_, "tz", settings_.timezone, sizeof(settings_.timezone));
  read_str(prefs_, "wx_lat", settings_.weather_lat, sizeof(settings_.weather_lat));
  read_str(prefs_, "wx_lon", settings_.weather_lon, sizeof(settings_.weather_lon));
  read_str(prefs_, "ping_gw", settings_.ping_gw, sizeof(settings_.ping_gw));
  read_str(prefs_, "ping_vps", settings_.ping_vps, sizeof(settings_.ping_vps));
  read_str(prefs_, "ping_dns", settings_.ping_dns, sizeof(settings_.ping_dns));
  read_str(prefs_, "ota_url", settings_.ota_manifest_url, sizeof(settings_.ota_manifest_url));
  read_str(prefs_, "note", settings_.note, sizeof(settings_.note));
  if (prefs_.isKey("bright")) {
    settings_.brightness = duty_to_brightness_percent(
        prefs_.getUChar("bright", settings_.brightness));
  }
  settings_.brightness_scale = 2;
  settings_.night_mode = prefs_.getBool("night", settings_.night_mode);
  settings_.auto_ota = prefs_.getBool("auto_ota", settings_.auto_ota);
}

Settings NvsSettings::get() const {
  std::lock_guard<std::mutex> lock(mutex_);
  return settings_;
}

void NvsSettings::save(const Settings& settings) { (void)save_checked(settings); }

NvsSettings::SaveStatus NvsSettings::write_blob_locked() {
  if (!ready_) {
    return SaveStatus::WriteFailed;
  }
  if (migration_deferred_) {
    return SaveStatus::Deferred;
  }
  FlashGuard flash;
  if (!flash.locked()) {
    // An OTA/web flash write owns the flash; keep dirty_ set so tick() can
    // retry after the operation finishes.
    return SaveStatus::FlashBusy;
  }
  // One NVS blob keeps the update transactional: a failed commit leaves the
  // previous blob untouched instead of persisting a mix of old/new keys.
  SettingsBlob blob{};
  blob.magic = kBlobMagic;
  blob.version = kBlobVersion;
  blob.size = sizeof(Settings);
  blob.sd_hash = sd_hash_;
  blob.sd_hash_valid = sd_hash_valid_;
  blob.settings = settings_;
  if (prefs_.putBytes(kBlobKey, &blob, sizeof(blob)) != sizeof(blob)) {
    return SaveStatus::WriteFailed;
  }
  return SaveStatus::Ok;
}

NvsSettings::SaveStatus NvsSettings::save_checked_locked(
    const Settings& settings) {
  const Settings previous = settings_;
  const bool was_dirty = dirty_;
  Settings normalized = settings;
  normalize_brightness(normalized);
  settings_sanitize(normalized);
  if (!settings_bool_fields_valid(normalized)) {
    LOGE("settings: refusing to persist invalid bool representation");
    return SaveStatus::Invalid;
  }
  if (migration_deferred_) {
    LOGE("settings: NVS migration deferred until OTA image confirmation");
    return SaveStatus::Deferred;
  }
  settings_ = normalized;
  const SaveStatus write = write_blob_locked();
  if (write != SaveStatus::Ok) {
    settings_ = previous;
    dirty_ = was_dirty;
    if (dirty_) {
      dirty_since_ = millis();
    }
    LOGE("settings: NVS blob write failed, keeping previous values");
    return write;
  }
  dirty_ = false;
  if (migrated_) {
    remove_legacy_keys(prefs_);
    migrated_ = false;
    LOGI("nvs: settings blob migrated to v%u", kBlobVersion);
  }
  ++generation_;
  LOGI("settings: saved to NVS");
  return SaveStatus::Ok;
}

NvsSettings::SaveStatus NvsSettings::save_checked_status(
    const Settings& settings) {
  std::lock_guard<std::mutex> lock(mutex_);
  return save_checked_locked(settings);
}

bool NvsSettings::save_checked(const Settings& settings) {
  return save_checked_status(settings) == SaveStatus::Ok;
}

NvsSettings::SaveStatus NvsSettings::save_wifi_credentials(
    const char* ssid, const char* password) {
  std::lock_guard<std::mutex> lock(mutex_);
  Settings next = settings_;
  const int ssid_len = std::snprintf(
      next.wifi_ssid, sizeof(next.wifi_ssid), "%s",
      ssid != nullptr ? ssid : "");
  const int pass_len = std::snprintf(
      next.wifi_password, sizeof(next.wifi_password), "%s",
      password != nullptr ? password : "");
  if (ssid_len < 0 ||
      ssid_len >= static_cast<int>(sizeof(next.wifi_ssid)) ||
      pass_len < 0 ||
      pass_len >= static_cast<int>(sizeof(next.wifi_password))) {
    return SaveStatus::Invalid;
  }
  return save_checked_locked(next);
}

bool NvsSettings::save_current() {
  std::lock_guard<std::mutex> lock(mutex_);
  return save_checked_locked(settings_) == SaveStatus::Ok;
}

bool NvsSettings::migration_deferred() const {
  std::lock_guard<std::mutex> lock(mutex_);
  return migration_deferred_;
}

uint32_t NvsSettings::generation() const {
  std::lock_guard<std::mutex> lock(mutex_);
  return generation_;
}

void NvsSettings::mark_dirty_locked() {
  dirty_ = true;
  dirty_since_ = millis();
  ++generation_;
}

void NvsSettings::set_brightness(uint8_t percent) {
  percent = clamp_brightness_percent(percent);
  std::lock_guard<std::mutex> lock(mutex_);
  if (settings_.brightness == percent) return;
  settings_.brightness = percent;
  mark_dirty_locked();
}

void NvsSettings::set_backlight_config(uint16_t pwm_hz, uint8_t min_duty) {
  if (pwm_hz < 100) pwm_hz = 100;
  if (pwm_hz > 20000) pwm_hz = 20000;
  if (min_duty < 1) min_duty = 1;
  if (min_duty > 100) min_duty = 100;
  std::lock_guard<std::mutex> lock(mutex_);
  if (settings_.backlight_pwm_hz == pwm_hz &&
      settings_.backlight_min_duty == min_duty) {
    return;
  }
  settings_.backlight_pwm_hz = pwm_hz;
  settings_.backlight_min_duty = min_duty;
  mark_dirty_locked();
}

void NvsSettings::set_night_mode(bool enabled) {
  std::lock_guard<std::mutex> lock(mutex_);
  if (settings_.night_mode == enabled) return;
  settings_.night_mode = enabled;
  mark_dirty_locked();
}

void NvsSettings::set_timezone(const char* timezone) {
  if (timezone == nullptr) return;
  std::lock_guard<std::mutex> lock(mutex_);
  if (std::strncmp(settings_.timezone, timezone, sizeof(settings_.timezone)) == 0) {
    return;
  }
  std::strncpy(settings_.timezone, timezone, sizeof(settings_.timezone) - 1);
  settings_.timezone[sizeof(settings_.timezone) - 1] = '\0';
  mark_dirty_locked();
}

void NvsSettings::set_date_format(DateFormat format) {
  if (static_cast<uint8_t>(format) > 2) return;
  std::lock_guard<std::mutex> lock(mutex_);
  if (settings_.date_format == format) return;
  settings_.date_format = format;
  mark_dirty_locked();
}

void NvsSettings::set_weather_enabled(bool enabled) {
  std::lock_guard<std::mutex> lock(mutex_);
  if (settings_.weather_enabled == enabled) return;
  settings_.weather_enabled = enabled;
  mark_dirty_locked();
}

void NvsSettings::set_external(bool enabled, const char* ip,
                               const char* token) {
  std::lock_guard<std::mutex> lock(mutex_);
  bool changed = false;

  if (settings_.purifier_enabled != enabled) {
    settings_.purifier_enabled = enabled;
    changed = true;
  }
  if (ip != nullptr && std::strcmp(settings_.purifier_ip, ip) != 0) {
    std::strncpy(settings_.purifier_ip, ip,
                 sizeof(settings_.purifier_ip) - 1);
    settings_.purifier_ip[sizeof(settings_.purifier_ip) - 1] = '\0';
    changed = true;
  }
  if (token != nullptr && token[0] != '\0' &&
      std::strcmp(settings_.purifier_token, token) != 0) {
    std::strncpy(settings_.purifier_token, token,
                 sizeof(settings_.purifier_token) - 1);
    settings_.purifier_token[sizeof(settings_.purifier_token) - 1] = '\0';
    changed = true;
  }

  if (changed) {
    mark_dirty_locked();
  }
}

void NvsSettings::set_rotation(bool enabled, uint16_t interval_s) {
  if (interval_s < 10) interval_s = 10;
  if (interval_s > 300) interval_s = 300;
  std::lock_guard<std::mutex> lock(mutex_);
  if (settings_.rotation_enabled == enabled &&
      settings_.rotation_interval_s == interval_s) {
    return;
  }
  settings_.rotation_enabled = enabled;
  settings_.rotation_interval_s = interval_s;
  mark_dirty_locked();
}

void NvsSettings::set_note_enabled(bool enabled) {
  std::lock_guard<std::mutex> lock(mutex_);
  if (settings_.note_enabled == enabled) return;
  settings_.note_enabled = enabled;
  mark_dirty_locked();
}

void NvsSettings::set_purifier_interval(uint16_t interval_s) {
  if (interval_s < 60) interval_s = 60;
  if (interval_s > 3600) interval_s = 3600;
  std::lock_guard<std::mutex> lock(mutex_);
  if (settings_.purifier_interval_s == interval_s) return;
  settings_.purifier_interval_s = interval_s;
  mark_dirty_locked();
}

void NvsSettings::set_docker(bool enabled, const char* url, const char* token,
                             uint16_t interval_s) {
  if (interval_s < 30) interval_s = 30;
  if (interval_s > 3600) interval_s = 3600;
  std::lock_guard<std::mutex> lock(mutex_);
  bool changed = settings_.docker_enabled != enabled ||
                 settings_.docker_interval_s != interval_s;
  settings_.docker_enabled = enabled;
  settings_.docker_interval_s = interval_s;
  const bool url_changed =
      copy_changed(settings_.docker_url, sizeof(settings_.docker_url), url);
  if (url_changed) {
    changed = true;
  }
  if (token != nullptr && token[0] != '\0') {
    if (copy_changed(settings_.docker_token, sizeof(settings_.docker_token),
                     token)) {
      changed = true;
    }
  } else if (url_changed &&
             text_present(settings_.docker_token,
                          sizeof(settings_.docker_token))) {
    // Match the web form: never send the old token to a new endpoint.
    std::memset(settings_.docker_token, 0, sizeof(settings_.docker_token));
    changed = true;
  }
  if (changed) {
    mark_dirty_locked();
  }
}

void NvsSettings::set_docker_selection(const char* const* names,
                                       uint8_t count) {
  if (count > kMaxDockerSelected) count = kMaxDockerSelected;
  std::lock_guard<std::mutex> lock(mutex_);
  char next[kMaxDockerSelected][32] = {};
  for (uint8_t i = 0; i < count; ++i) {
    if (names != nullptr && names[i] != nullptr) {
      copy_changed(next[i], sizeof(next[i]), names[i]);
    }
  }
  bool changed = settings_.docker_selected_count != count;
  for (size_t i = 0; i < kMaxDockerSelected; ++i) {
    char* slot = docker_selected_at(settings_, i);
    if (slot == nullptr) continue;
    if (std::strcmp(slot, next[i]) != 0) {
      changed = true;
      copy_str(slot, sizeof(settings_.docker_selected[0]), String(next[i]));
    }
  }
  settings_.docker_selected_count = count;
  if (changed) {
    mark_dirty_locked();
  }
}

void NvsSettings::set_transmission(bool enabled, const char* url,
                                   const char* user, const char* password,
                                   uint16_t interval_s) {
  if (interval_s < 10) interval_s = 10;
  if (interval_s > 600) interval_s = 600;
  std::lock_guard<std::mutex> lock(mutex_);
  bool changed = settings_.transmission_enabled != enabled ||
                 settings_.transmission_interval_s != interval_s;
  settings_.transmission_enabled = enabled;
  settings_.transmission_interval_s = interval_s;
  const bool url_changed = copy_changed(
      settings_.transmission_url, sizeof(settings_.transmission_url), url);
  const bool user_changed = copy_changed(
      settings_.transmission_user, sizeof(settings_.transmission_user), user);
  if (url_changed || user_changed) {
    changed = true;
  }
  if (password != nullptr && password[0] != '\0') {
    if (copy_changed(settings_.transmission_password,
                     sizeof(settings_.transmission_password), password)) {
      changed = true;
    }
  } else if ((url_changed || user_changed) &&
             text_present(settings_.transmission_password,
                          sizeof(settings_.transmission_password))) {
    // Match the web form: never send the old password to a new endpoint/user.
    std::memset(settings_.transmission_password, 0,
                sizeof(settings_.transmission_password));
    changed = true;
  }
  if (changed) {
    mark_dirty_locked();
  }
}

void NvsSettings::set_opencode(bool enabled, const char* url,
                                 const char* token, uint16_t interval_s) {
  if (interval_s < 30) interval_s = 30;
  if (interval_s > 3600) interval_s = 3600;
  std::lock_guard<std::mutex> lock(mutex_);
  bool changed = settings_.opencode_enabled != enabled ||
                 settings_.opencode_interval_s != interval_s;
  settings_.opencode_enabled = enabled;
  settings_.opencode_interval_s = interval_s;
  const bool url_changed =
      copy_changed(settings_.opencode_url, sizeof(settings_.opencode_url), url);
  if (url_changed) {
    changed = true;
  }
  if (token != nullptr && token[0] != '\0') {
    if (copy_changed(settings_.opencode_token,
                     sizeof(settings_.opencode_token), token)) {
      changed = true;
    }
  } else if (url_changed &&
             text_present(settings_.opencode_token,
                          sizeof(settings_.opencode_token))) {
    // Match the web form: never send the old token to a new endpoint.
    std::memset(settings_.opencode_token, 0, sizeof(settings_.opencode_token));
    changed = true;
  }
  if (changed) {
    mark_dirty_locked();
  }
}

void NvsSettings::clear_external_token() {
  std::lock_guard<std::mutex> lock(mutex_);
  if (text_present(settings_.purifier_token,
                   sizeof(settings_.purifier_token)) ||
      settings_.purifier_enabled) {
    std::memset(settings_.purifier_token, 0,
                sizeof(settings_.purifier_token));
    settings_.purifier_enabled = false;
    mark_dirty_locked();
  }
}

void NvsSettings::clear_docker_token() {
  std::lock_guard<std::mutex> lock(mutex_);
  if (text_present(settings_.docker_token, sizeof(settings_.docker_token))) {
    std::memset(settings_.docker_token, 0, sizeof(settings_.docker_token));
    mark_dirty_locked();
  }
}

void NvsSettings::clear_transmission_password() {
  std::lock_guard<std::mutex> lock(mutex_);
  if (text_present(settings_.transmission_password,
                   sizeof(settings_.transmission_password))) {
    std::memset(settings_.transmission_password, 0,
                sizeof(settings_.transmission_password));
    mark_dirty_locked();
  }
}

void NvsSettings::clear_opencode_token() {
  std::lock_guard<std::mutex> lock(mutex_);
  if (text_present(settings_.opencode_token,
                   sizeof(settings_.opencode_token))) {
    std::memset(settings_.opencode_token, 0, sizeof(settings_.opencode_token));
    mark_dirty_locked();
  }
}

void NvsSettings::set_schedule_brightness(uint8_t evening, uint8_t night) {
  evening = clamp_brightness_percent(evening);
  night = clamp_brightness_percent(night);
  std::lock_guard<std::mutex> lock(mutex_);
  if (settings_.evening_brightness == evening &&
      settings_.night_brightness == night) {
    return;
  }
  settings_.evening_brightness = evening;
  settings_.night_brightness = night;
  mark_dirty_locked();
}

void NvsSettings::set_schedule(const NightSchedule& schedule) {
  std::lock_guard<std::mutex> lock(mutex_);
  if (settings_.schedule.enabled == schedule.enabled &&
      settings_.schedule.evening_min == schedule.evening_min &&
      settings_.schedule.night_min == schedule.night_min &&
      settings_.schedule.day_min == schedule.day_min) {
    return;
  }
  settings_.schedule = schedule;
  mark_dirty_locked();
}

bool NvsSettings::has_sd_config_hash() const {
  std::lock_guard<std::mutex> lock(mutex_);
  return sd_hash_valid_;
}

uint32_t NvsSettings::sd_config_hash() const {
  std::lock_guard<std::mutex> lock(mutex_);
  return sd_hash_;
}

bool NvsSettings::set_sd_config_hash(uint32_t hash) {
  std::lock_guard<std::mutex> lock(mutex_);
  const uint32_t previous_hash = sd_hash_;
  const bool previous_valid = sd_hash_valid_;
  sd_hash_ = hash;
  sd_hash_valid_ = true;
  if (write_blob_locked() != SaveStatus::Ok) {
    sd_hash_ = previous_hash;
    sd_hash_valid_ = previous_valid;
    LOGW("settings: failed to persist microSD config hash");
    return false;
  }
  return true;
}

void NvsSettings::tick() {
  std::lock_guard<std::mutex> lock(mutex_);
  if (!dirty_ || migration_deferred_ ||
      (millis() - dirty_since_) <= 900) {
    return;
  }
  if (flash_busy()) {
    // OTA owns flash; keep the dirty flag/timestamp and save right after it.
    return;
  }
  // Keep the snapshot and the write under one lock so a render-task slider
  // change cannot be overwritten by a stale copy.
  if (save_checked_locked(settings_) != SaveStatus::Ok) {
    LOGW("settings: debounced save failed");
  }
}

}  // namespace tablo
