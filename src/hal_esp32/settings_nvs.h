#pragma once

#include <Preferences.h>
#include <mutex>

#include "core/settings.h"

namespace tablo {

class NvsSettings : public ISettingsStore {
 public:
  bool begin();
  Settings get() const override;
  void save(const Settings& settings) override;

  /** Save and report whether every NVS key was committed. */
  bool save_checked(const Settings& settings);

  /** Commit the current in-memory settings under one mutex. */
  bool save_current();

  /** Monotonic counter bumped on every settings mutation/save. */
  uint32_t generation() const;

  void set_brightness(uint8_t percent);
  void set_night_mode(bool enabled);
  void set_schedule(const NightSchedule& schedule);
  void set_schedule_brightness(uint8_t evening, uint8_t night);
  void set_timezone(const char* timezone);
  void set_date_format(DateFormat format);
  void set_weather_enabled(bool enabled);
  void set_external(bool enabled, const char* ip, const char* token);
  void set_rotation(bool enabled, uint16_t interval_s);
  void set_purifier_interval(uint16_t interval_s);
  void set_docker(bool enabled, const char* url, const char* token,
                  uint16_t interval_s);
  void set_docker_selection(const char* const* names, uint8_t count);
  void set_transmission(bool enabled, const char* url, const char* user,
                        const char* password, uint16_t interval_s);
  void set_opencode(bool enabled, const char* url, const char* token,
                      uint16_t interval_s);
  void clear_external_token();
  void clear_docker_token();
  void clear_transmission_password();
  void clear_opencode_token();
  void tick();  // debounced NVS write for UI-driven runtime changes

  /** Hash of the last successfully applied microSD config (0 if none). */
  bool has_sd_config_hash() const;
  uint32_t sd_config_hash() const;
  bool set_sd_config_hash(uint32_t hash);

 private:
  void load_locked();
  void load_legacy_locked();
  bool write_blob_locked();
  bool save_checked_locked(const Settings& settings);
  void mark_dirty_locked();

  mutable std::mutex mutex_;
  Preferences prefs_;
  Settings settings_;
  bool dirty_ = false;
  uint32_t dirty_since_ = 0;
  uint32_t generation_ = 0;
  bool ready_ = false;
  bool migrated_ = false;
  bool sd_hash_valid_ = false;
  uint32_t sd_hash_ = 0;
};

}  // namespace tablo
