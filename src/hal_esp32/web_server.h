#pragma once

#include <WebServer.h>

#include "core/upload_tracker.h"
#include "settings_nvs.h"

namespace tablo {

class WebServerService {
 public:
  WebServerService(NvsSettings& settings, int port = 80,
                   const Settings* auth_override = nullptr);
  void begin(bool rescue_mode);
  void loop();

 private:
  void setup_routes(bool rescue_mode);
  bool authorized();
  bool validate_csrf();
  bool same_origin_request();
  void send_auth_required();
  void fail_upload(const char* reason);
  void abort_upload(bool stop_client, bool apply_backlight);
  void apply_config_form(Settings& s);
  String config_page(const String& message = "",
                     const Settings* values = nullptr,
                     const char* focus_id = nullptr);
  String update_page(const String& message = "") const;
  void handle_root();
  void handle_config_get();
  void handle_config_post();
  void handle_update_get();
  void handle_logs();
  void handle_upload_write();
  void handle_upload_done();

  NvsSettings& settings_;
  Settings auth_override_{};
  bool auth_override_valid_ = false;
  WebServer server_;
  char csrf_token_[33] = "";
  bool started_ = false;
  bool rescue_mode_ = false;
  bool upload_allowed_ = false;
  bool upload_ok_ = false;
  bool upload_paused_ = false;
  bool upload_flash_locked_ = false;
  uint32_t upload_started_ms_ = 0;
  UploadTracker upload_tracker_;

  struct AuthThrottle {
    IPAddress ip;
    uint8_t failures = 0;
    uint32_t last_failure_ms = 0;
    uint32_t block_until_ms = 0;
  };
  static constexpr size_t kAuthSlots = 8;
  AuthThrottle auth_[kAuthSlots];
  uint16_t global_auth_failures_ = 0;
  uint32_t global_auth_window_ms_ = 0;
  uint32_t global_auth_block_until_ms_ = 0;
  bool auth_blocked_ = false;
  uint32_t auth_retry_after_s_ = 0;
};

}  // namespace tablo
