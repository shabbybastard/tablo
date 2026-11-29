#pragma once

#include <WebServer.h>

#include "settings_nvs.h"

namespace tablo {

class WebServerService {
 public:
  explicit WebServerService(NvsSettings& settings, int port = 80);
  void begin(bool rescue_mode);
  void loop();

 private:
  void setup_routes(bool rescue_mode);
  bool authorized();
  bool validate_csrf();
  bool same_origin_request();
  void send_auth_required();
  void fail_upload(const char* reason);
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
  void handle_upload_start();
  void handle_upload_write();
  void handle_upload_done();

  NvsSettings& settings_;
  WebServer server_;
  char csrf_token_[33] = "";
  bool started_ = false;
  bool rescue_mode_ = false;
  bool upload_allowed_ = false;
  bool upload_ok_ = false;
  bool upload_paused_ = false;
  uint32_t upload_started_ms_ = 0;
  size_t upload_bytes_ = 0;

  struct AuthThrottle {
    IPAddress ip;
    uint8_t failures = 0;
    uint32_t block_until_ms = 0;
  };
  static constexpr size_t kAuthSlots = 8;
  AuthThrottle auth_[kAuthSlots];
  size_t auth_next_ = 0;
};

}  // namespace tablo
