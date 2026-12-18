#include "web_server.h"

#include <Arduino.h>
#include <Update.h>
#include <WiFi.h>
#include <esp_random.h>

#include <cmath>
#include <cstdlib>
#include <cstring>

#include "backlight.h"
#include "boot_guard.h"
#include "core/miio.h"
#include "core/settings_json.h"
#include "core/settings_validate.h"
#include "core/state_store.h"
#include "flash_guard.h"
#include "log_ring.h"
#include "net_auth.h"
#include "qemu.h"
#include "render.h"
#include "watchdog.h"

namespace tablo {
namespace {

constexpr size_t kMaxUploadBytes = 0x5F0000;
constexpr size_t kMaxConfigBodyBytes = 16384;
constexpr uint32_t kUploadTimeoutMs = 120000;
constexpr size_t kMinUploadBytesPerSecond = 1024;
constexpr uint8_t kAuthFailureLimit = 5;
constexpr uint32_t kAuthBlockMs = 30000;
constexpr uint32_t kAuthFailureWindowMs = 30000;
constexpr uint16_t kGlobalAuthFailureLimit = 25;

bool has_control_chars(const String& value) {
  for (size_t i = 0; i < value.length(); ++i) {
    const unsigned char c = static_cast<unsigned char>(value[i]);
    if (c < 0x20 || c == 0x7F) return true;
  }
  return false;
}

String log_safe(const String& value) {
  String out = value;
  for (size_t i = 0; i < out.length(); ++i) {
    const unsigned char c = static_cast<unsigned char>(out[i]);
    if (c < 0x20 || c == 0x7F) out[i] = ' ';
  }
  return out;
}

bool valid_coordinate(const String& value, double minimum, double maximum) {
  if (value.length() == 0) return true;
  char* end = nullptr;
  const double parsed = std::strtod(value.c_str(), &end);
  return end != value.c_str() && *end == '\0' && std::isfinite(parsed) &&
         parsed >= minimum && parsed <= maximum;
}

bool request_host_allowed(const String& request_host) {
  String allowed[8];
  size_t count = 0;
  auto add_ip = [&](const IPAddress& ip) {
    const String host = net_auth::normalize_host_token(ip.toString());
    if (host.length() == 0 || host == "0.0.0.0" || host == "::" ||
        host == "0:0:0:0:0:0:0:0") {
      return;
    }
    allowed[count++] = host;
  };
  add_ip(WiFi.localIP());
  add_ip(WiFi.softAPIP());
  add_ip(WiFi.globalIPv6());
  add_ip(WiFi.linkLocalIPv6());
  add_ip(WiFi.softAPlinkLocalIPv6());
  allowed[count++] = "tablo.local";
  for (size_t i = 0; i < count; ++i) {
    if (request_host.equalsIgnoreCase(allowed[i])) return true;
  }
  return false;
}

bool same_origin(const String& origin, const String& host) {
  String request_host;
  if (!net_auth::parse_authority_host(host, request_host)) return false;
  if (!request_host_allowed(request_host)) return false;
  if (origin.length() == 0) return true;  // non-browser clients use the token
  if (origin == "null") return false;
  const String origin_host = net_auth::origin_host(origin);
  if (origin_host.length() == 0) return false;
  return origin_host.equalsIgnoreCase(request_host);
}

void apply_page_security_headers(WebServer& server) {
  server.sendHeader("Cache-Control", "no-store");
  server.sendHeader("X-Content-Type-Options", "nosniff");
  server.sendHeader("X-Frame-Options", "DENY");
}

String esc(const String& in) {
  String out;
  out.reserve(in.length() + 8);
  for (size_t i = 0; i < in.length(); ++i) {
    const char c = in[i];
    switch (c) {
      case '&': out += "&amp;"; break;
      case '<': out += "&lt;"; break;
      case '>': out += "&gt;"; break;
      case '"': out += "&quot;"; break;
      case '\'': out += "&#39;"; break;
      default: out += c; break;
    }
  }
  return out;
}

void copy_arg(const String& value, char* dst, size_t cap, bool keep_empty = false) {
  if (keep_empty && value.length() == 0) return;
  std::strncpy(dst, value.c_str(), cap - 1);
  dst[cap - 1] = '\0';
}

bool arg_fits(const String& value, size_t cap) {
  return cap > 0 && value.length() <= cap - 1;
}

bool parse_interval_arg(const String& value, uint16_t& out) {
  if (value.length() == 0) return false;
  uint32_t parsed = 0;
  for (size_t i = 0; i < value.length(); ++i) {
    const char c = value[i];
    if (c < '0' || c > '9') return false;
    parsed = parsed * 10U + static_cast<uint32_t>(c - '0');
    if (parsed > 65535U) return false;
  }
  if (parsed == 0) return false;
  out = static_cast<uint16_t>(parsed);
  return true;
}

bool parse_percent_arg(const String& value, uint8_t& out) {
  if (value.length() == 0) return false;
  char* end = nullptr;
  const long parsed = std::strtol(value.c_str(), &end, 10);
  if (end == value.c_str() || *end != '\0' || parsed < 0 || parsed > 100) {
    return false;
  }
  out = static_cast<uint8_t>(parsed);
  return true;
}

void field(String& html, const char* label, const char* name, const char* value,
           const char* type = "text", const char* hint = nullptr,
           const char* attrs = nullptr) {
  html += "<label class=field><span>" + String(label) + "</span><input type=" +
          type + " name=" + name + " value=\"" + esc(value ? value : "") + "\"";
  if (hint) html += String(" placeholder=\"") + hint + "\"";
  if (attrs) html += String(" ") + attrs;
  html += "></label>";
}

bool valid_focus_id(const char* id) {
  static const char* const ids[] = {
      "display", "schedule", "network", "weather", "purifier",
      "docker",  "transmission", "opencode", "icmp", "ota",
  };
  if (id == nullptr || id[0] == '\0') return false;
  for (const char* known : ids) {
    if (std::strcmp(id, known) == 0) return true;
  }
  return false;
}

void section_start(String& html, const char* id, const char* title,
                   const String& summary, const char* focus_id,
                   const String& message, bool open_by_default = false) {
  const bool focused =
      valid_focus_id(focus_id) && std::strcmp(focus_id, id) == 0;
  html += "<details id=\"";
  html += id;
  html += "\" class=card";
  if (open_by_default || focused) html += " open";
  html += "><summary><span>";
  html += title;
  html += "</span><small>";
  html += esc(summary);
  html += "</small></summary><div class=body>";
  if (focused && message.length() != 0) {
    html += "<p class=err>" + esc(message) + "</p>";
  }
}

const char* focus_for_validation_error(const char* error) {
  if (error == nullptr) return nullptr;
  if (std::strncmp(error, "rotation", 8) == 0 ||
      std::strncmp(error, "note", 4) == 0) {
    return "display";
  }
  if (std::strncmp(error, "purifier", 8) == 0) return "purifier";
  if (std::strncmp(error, "docker", 6) == 0 ||
      std::strncmp(error, "Docker", 6) == 0) {
    return "docker";
  }
  if (std::strncmp(error, "transmission", 12) == 0 ||
      std::strncmp(error, "Transmission", 12) == 0) {
    return "transmission";
  }
  if (std::strncmp(error, "opencode", 8) == 0 ||
      std::strncmp(error, "OpenCode", 8) == 0) {
    return "opencode";
  }
  return nullptr;
}

String page_head(const char* title) {
  String s;
  s.reserve(9000);
  s += "<!doctype html><html lang=ru><head><meta charset=utf-8>"
       "<meta name=viewport content='width=device-width,initial-scale=1'>"
       "<title>";
  s += title;
  s += "</title><style>"
       "*{box-sizing:border-box}"
       "body{margin:0;min-height:100vh;background:"
       "radial-gradient(900px 500px at 12% -10%,#143247 0,transparent 62%),"
       "radial-gradient(700px 420px at 100% 0,#173126 0,transparent 58%),"
       "#0a0e13;color:#e7edf5;font:15px/1.55 system-ui,-apple-system,"
       "BlinkMacSystemFont,'Segoe UI',sans-serif}"
       "main{max-width:840px;margin:0 auto;padding:28px 16px 54px}"
       ".hero{display:flex;align-items:flex-end;justify-content:space-between;"
       "gap:16px;margin:0 4px 18px}"
       "h1{font-size:29px;letter-spacing:-.03em;margin:0}"
       ".sub{color:#8fa3b8;margin:5px 0 0;font-size:14px}"
       ".badge{border:1px solid #2b4658;background:#0f1b24;color:#8fd6ff;"
       "padding:6px 10px;border-radius:999px;font-size:12px;font-weight:700;"
       "white-space:nowrap}"
       ".warning{margin:0 0 14px;padding:13px 15px;border:1px solid #6d4b1f;"
       "background:#241b0d;color:#ffd18a;border-radius:12px;font-size:14px}"
       "section{background:linear-gradient(180deg,#121b24,#0f161d);"
       "border:1px solid #24313d;border-radius:16px;padding:18px;margin:0}"
       ".btn{display:inline-block;margin:8px 8px 0 0;padding:10px 14px;"
       "border-radius:10px;background:#1b2835;color:#d9e6f2;text-decoration:none;"
       "border:1px solid #2d3b49}"
       "form{display:flex;flex-direction:column;gap:12px}"
       "details.card{background:linear-gradient(180deg,#121b24,#0f161d);"
       "border:1px solid #24313d;border-radius:16px;overflow:hidden;"
       "box-shadow:0 14px 44px #0004}"
       "summary{list-style:none;cursor:pointer;display:flex;align-items:center;"
       "gap:12px;padding:15px 18px;font-weight:650;color:#dbe8f5;"
       "user-select:none}"
       "summary::-webkit-details-marker{display:none}"
       "summary::after{content:'\\2304';font-size:20px;line-height:1;"
       "color:#6fbde8;transition:transform .16s ease;margin-left:2px}"
       "details[open]>summary::after{transform:rotate(180deg)}"
       "summary small{font-weight:400;color:#7e91a5;font-size:13px;"
       "margin-left:auto;white-space:nowrap}"
       ".body{padding:4px 18px 18px;border-top:1px solid #1f2b36}"
       ".grid{display:grid;grid-template-columns:repeat(auto-fit,minmax(210px,1fr));"
       "gap:10px 12px}"
       ".field{display:flex;flex-direction:column;gap:5px;margin-top:12px;"
       "color:#aebdcc;font-size:13px}"
       ".field input,.field select{width:100%;padding:11px 12px;"
       "border-radius:10px;border:1px solid #2b3a48;background:#0a1118;"
       "color:#e7edf5;font-size:15px;outline:none}"
       ".field input:focus,.field select:focus{border-color:#4fc3f7;"
       "box-shadow:0 0 0 3px #4fc3f733}"
       "input[type=file]{width:100%;padding:14px;border:1px dashed #3a5064;"
       "border-radius:12px;background:#0a1118;color:#b8c5d3;margin-bottom:12px}"
       ".check{display:flex;align-items:center;gap:9px;margin-top:14px;"
       "color:#c7d5e3;font-size:14px}"
       ".check input{width:17px;height:17px;accent-color:#4fc3f7}"
       "p{color:#91a0b0;margin:10px 0 0}.muted{color:#647486;font-size:13px}"
       "code{color:#8fd6ff}"
       ".actions{position:sticky;bottom:0;padding:14px 0 6px;display:flex;"
       "justify-content:flex-end;background:linear-gradient(180deg,#0a0e1300,"
       "#0a0e13 38%)}"
       "button{padding:12px 20px;border:0;border-radius:10px;"
       "background:linear-gradient(135deg,#4fc3f7,#43e0b0);color:#021018;"
       "font-weight:800;font-size:15px;cursor:pointer;"
       "box-shadow:0 10px 24px #4fc3f733}"
       "button:hover{filter:brightness(1.06)}"
       ".ok{color:#7ee0a1}.err{color:#ff8a80}"
       "@media(max-width:560px){main{padding:18px 12px 36px}"
       ".hero{align-items:flex-start;flex-direction:column}"
       ".grid{grid-template-columns:1fr}summary{padding:14px}"
       ".body{padding:4px 14px 16px}.actions{justify-content:stretch}"
       ".actions button{width:100%}}"
       "</style></head><body><main>";
  return s;
}

String page_foot(const char* extra = "") {
  String s = "<p class=muted>";
  s += extra;
  s += "</p></main></body></html>";
  return s;
}
}  // namespace

WebServerService::WebServerService(NvsSettings& settings, int port,
                                   const Settings* auth_override)
    : settings_(settings), server_(port) {
  if (auth_override != nullptr) {
    auth_override_ = *auth_override;
    auth_override_valid_ = true;
  }
}

void WebServerService::begin(bool rescue_mode) {
  rescue_mode_ = rescue_mode;
  if (qemu_detected()) {
    // QEMU has no Wi-Fi PHY and therefore no lwIP TCP/IP thread. Binding a
    // socket here asserts inside lwIP, so keep the service offline.
    LOGW("web: not started in QEMU (Wi-Fi/LWIP are not modeled)");
    return;
  }
  uint8_t random[16] = {};
  esp_fill_random(random, sizeof(random));
  for (size_t i = 0; i < sizeof(random); ++i) {
    std::snprintf(csrf_token_ + i * 2, 3, "%02x", random[i]);
  }
  static const char* kCsrfHeaders[] = {"Origin", "Sec-Fetch-Site"};
  server_.collectHeaders(kCsrfHeaders, 2);
  server_.setRequestBodyLimit(kMaxConfigBodyBytes);
  server_.setRequestBodyLimit("/update",
                             kMaxUploadBytes + UploadTracker::kMultipartOverheadBytes);
  setup_routes(rescue_mode);
  server_.begin();
  started_ = true;
  LOGI("web: server started in %s mode", rescue_mode ? "RESCUE" : "normal");
}

void WebServerService::setup_routes(bool rescue_mode) {
  server_.on("/", HTTP_GET, [this]() { handle_root(); });
  server_.on("/update", HTTP_GET, [this]() { handle_update_get(); });
  server_.on("/update", HTTP_POST, [this]() { handle_upload_done(); },
             [this]() { handle_upload_write(); });
  server_.on("/logs", HTTP_GET, [this]() { handle_logs(); });
  if (!rescue_mode) {
    server_.on("/config", HTTP_GET, [this]() { handle_config_get(); });
    server_.on("/config", HTTP_POST, [this]() { handle_config_post(); });
  }
  server_.onNotFound([this]() {
    server_.sendHeader("Location", rescue_mode_ ? "/update" : "/config");
    server_.send(302, "text/plain", "");
  });
}

bool WebServerService::authorized() {
  auth_blocked_ = false;
  auth_retry_after_s_ = 0;
  const Settings s = auth_override_valid_ ? auth_override_ : settings_.get();
  const IPAddress remote = server_.client().remoteIP();
  const uint32_t now_ms = millis();

  const auto set_blocked = [&](uint32_t until_ms) {
    const uint32_t remaining = until_ms - now_ms;
    auth_retry_after_s_ = (remaining + 999U) / 1000U;
    if (auth_retry_after_s_ == 0) auth_retry_after_s_ = 1;
    auth_blocked_ = true;
  };

  if (global_auth_block_until_ms_ != 0) {
    if (static_cast<int32_t>(now_ms - global_auth_block_until_ms_) < 0) {
      set_blocked(global_auth_block_until_ms_);
      return false;
    }
    global_auth_block_until_ms_ = 0;
    global_auth_failures_ = 0;
  }
  if (global_auth_failures_ > 0 &&
      static_cast<uint32_t>(now_ms - global_auth_window_ms_) >=
          kAuthFailureWindowMs) {
    global_auth_failures_ = 0;
  }

  AuthThrottle* slot = nullptr;
  for (size_t i = 0; i < kAuthSlots; ++i) {
    if (auth_[i].ip == remote) {
      slot = &auth_[i];
      break;
    }
  }
  if (slot != nullptr && slot->block_until_ms == 0 && slot->failures > 0 &&
      static_cast<uint32_t>(now_ms - slot->last_failure_ms) >=
          kAuthFailureWindowMs) {
    slot->failures = 0;
    slot->last_failure_ms = 0;
  }
  if (slot == nullptr) {
    // Reuse an empty slot first, then an expired block/failure window, then a
    // clean slot. Never evict an active block or live failure counter:
    // rotating source addresses must not reset the failed-attempt limit.
    for (size_t i = 0; i < kAuthSlots; ++i) {
      if (auth_[i].ip == IPAddress(0, 0, 0, 0)) {
        slot = &auth_[i];
        break;
      }
    }
    if (slot == nullptr) {
      for (size_t i = 0; i < kAuthSlots; ++i) {
        if (auth_[i].block_until_ms != 0 &&
            static_cast<int32_t>(now_ms - auth_[i].block_until_ms) >= 0) {
          slot = &auth_[i];
          break;
        }
        if (auth_[i].block_until_ms == 0 && auth_[i].failures > 0 &&
            static_cast<uint32_t>(now_ms - auth_[i].last_failure_ms) >=
                kAuthFailureWindowMs) {
          slot = &auth_[i];
          break;
        }
      }
    }
    if (slot == nullptr) {
      for (size_t i = 0; i < kAuthSlots; ++i) {
        if (auth_[i].block_until_ms == 0 && auth_[i].failures == 0) {
          slot = &auth_[i];
          break;
        }
      }
    }
    if (slot == nullptr) {
      // Every slot is blocked or holds live failures: reject the new address
      // instead of displacing a counter (the IP-rotation bypass).
      static uint32_t last_full_log_ms = 0;
      if (last_full_log_ms == 0 ||
          static_cast<uint32_t>(now_ms - last_full_log_ms) >= 5000U) {
        last_full_log_ms = now_ms;
        LOGW("web: auth throttle table full of active failures, rejecting");
      }
      set_blocked(now_ms + kAuthBlockMs);
      return false;
    }
    slot->ip = remote;
    slot->failures = 0;
    slot->last_failure_ms = 0;
    slot->block_until_ms = 0;
  }
  if (slot->block_until_ms != 0 &&
      static_cast<int32_t>(now_ms - slot->block_until_ms) < 0) {
    set_blocked(slot->block_until_ms);
    return false;
  }
  if (slot->block_until_ms != 0) {
    slot->failures = 0;
    slot->last_failure_ms = 0;
    slot->block_until_ms = 0;
  }
  const bool ok = server_.authenticate(s.admin_user, s.admin_password);
  if (ok) {
    slot->failures = 0;
    slot->last_failure_ms = 0;
    slot->block_until_ms = 0;
    return true;
  }
  slot->last_failure_ms = now_ms;
  if (slot->failures < kAuthFailureLimit) ++slot->failures;
  if (slot->failures >= kAuthFailureLimit) {
    slot->block_until_ms = now_ms + kAuthBlockMs;
    slot->failures = 0;
    slot->last_failure_ms = 0;
    LOGW("web: too many failed auth attempts, blocked for 30 s");
  }
  if (global_auth_failures_ == 0) {
    global_auth_window_ms_ = now_ms;
  }
  if (global_auth_failures_ < 1000) ++global_auth_failures_;
  if (global_auth_failures_ >= kGlobalAuthFailureLimit) {
    global_auth_block_until_ms_ = now_ms + kAuthBlockMs;
    global_auth_failures_ = 0;
    LOGW("web: too many failed auth attempts globally, blocked for 30 s");
  }
  return false;
}

void WebServerService::send_auth_required() {
  if (auth_blocked_) {
    server_.sendHeader("Retry-After", String(auth_retry_after_s_));
    server_.send(429, "text/plain; charset=utf-8", "Too Many Requests");
    auth_blocked_ = false;
    return;
  }
  server_.requestAuthentication();
}

bool WebServerService::validate_csrf() {
  // The token is generated once per boot and stays stable for all open tabs;
  // it is not rotated on a timer (which would break long-lived config pages).
  if (csrf_token_[0] == '\0') return false;
  const String token = server_.arg("csrf");
  return net_auth::constant_time_equals(token, csrf_token_);
}

bool WebServerService::same_origin_request() {
  const String fetch_site = server_.header("Sec-Fetch-Site");
  if (fetch_site.length() != 0 && fetch_site != "same-origin" &&
      fetch_site != "none") {
    return false;
  }
  return same_origin(server_.header("Origin"), server_.hostHeader());
}

void WebServerService::abort_upload(bool stop_client, bool apply_backlight) {
  const bool owned_flash = upload_flash_locked_;
  if (upload_paused_ || upload_ok_) Update.abort();
  if (upload_paused_) {
    render_resume();
    upload_paused_ = false;
  }
  if (owned_flash) {
    // Only release the panel hold if this upload acquired the flash guard;
    // a rejected request must not wake the screen during a GitHub OTA.
    backlight_release_hold();
    if (apply_backlight) apply_current_backlight();
    flash_unlock();
    upload_flash_locked_ = false;
  }
  upload_allowed_ = false;
  upload_ok_ = false;
  upload_tracker_.reset();
  if (stop_client) server_.client().stop();
}

void WebServerService::fail_upload(const char* reason) {
  LOGW("update: %s", reason != nullptr ? reason : "upload failed");
  abort_upload(true, true);
}

void WebServerService::loop() {
  if (started_) {
    server_.handleClient();
  }
}

void WebServerService::handle_root() {
  server_.sendHeader("Location", rescue_mode_ ? "/update" : "/config");
  server_.send(302, "text/plain", "");
}

void WebServerService::apply_config_form(Settings& s) {
  const Settings previous = s;

  copy_arg(server_.arg("wifi_ssid"), s.wifi_ssid, sizeof(s.wifi_ssid));
  copy_arg(server_.arg("wifi_pass"), s.wifi_password,
           sizeof(s.wifi_password), true);
  if (server_.hasArg("clear_wifi_pass")) {
    std::memset(s.wifi_password, 0, sizeof(s.wifi_password));
  }
  copy_arg(server_.arg("admin_user"), s.admin_user, sizeof(s.admin_user));
  copy_arg(server_.arg("admin_pass"), s.admin_password,
           sizeof(s.admin_password), true);
  copy_arg(server_.arg("tz"), s.timezone, sizeof(s.timezone));
  copy_arg(server_.arg("wx_lat"), s.weather_lat, sizeof(s.weather_lat));
  copy_arg(server_.arg("wx_lon"), s.weather_lon, sizeof(s.weather_lon));
  copy_arg(server_.arg("ping_gw"), s.ping_gw, sizeof(s.ping_gw));
  copy_arg(server_.arg("ping_vps"), s.ping_vps, sizeof(s.ping_vps));
  copy_arg(server_.arg("ping_dns"), s.ping_dns, sizeof(s.ping_dns));
  copy_arg(server_.arg("ota_url"), s.ota_manifest_url,
           sizeof(s.ota_manifest_url));

  const String purifier_ip = server_.arg("purifier_ip");
  const String purifier_token = server_.arg("purifier_token");
  copy_arg(purifier_ip, s.purifier_ip, sizeof(s.purifier_ip));
  copy_arg(purifier_token, s.purifier_token, sizeof(s.purifier_token), true);
  s.purifier_enabled = server_.hasArg("purifier_enabled");

  const String docker_url = server_.arg("docker_url");
  const String docker_token = server_.arg("docker_token");
  const String transmission_url = server_.arg("transmission_url");
  const String transmission_user = server_.arg("transmission_user");
  const String transmission_password = server_.arg("transmission_password");
  const String opencode_url = server_.arg("opencode_url");
  const String opencode_token = server_.arg("opencode_token");
  copy_arg(docker_url, s.docker_url, sizeof(s.docker_url));
  copy_arg(docker_token, s.docker_token, sizeof(s.docker_token), true);
  copy_arg(transmission_url, s.transmission_url, sizeof(s.transmission_url));
  copy_arg(transmission_user, s.transmission_user,
           sizeof(s.transmission_user));
  copy_arg(transmission_password, s.transmission_password,
           sizeof(s.transmission_password), true);
  copy_arg(opencode_url, s.opencode_url, sizeof(s.opencode_url));
  copy_arg(opencode_token, s.opencode_token, sizeof(s.opencode_token), true);

  if (docker_token.length() == 0 &&
      std::strcmp(s.docker_url, previous.docker_url) != 0) {
    std::memset(s.docker_token, 0, sizeof(s.docker_token));
  }
  if (transmission_password.length() == 0 &&
      (std::strcmp(s.transmission_url, previous.transmission_url) != 0 ||
       std::strcmp(s.transmission_user, previous.transmission_user) != 0)) {
    std::memset(s.transmission_password, 0, sizeof(s.transmission_password));
  }
  if (opencode_token.length() == 0 &&
      std::strcmp(s.opencode_url, previous.opencode_url) != 0) {
    std::memset(s.opencode_token, 0, sizeof(s.opencode_token));
  }
  if (purifier_token.length() == 0 &&
      std::strcmp(s.purifier_ip, previous.purifier_ip) != 0) {
    std::memset(s.purifier_token, 0, sizeof(s.purifier_token));
    s.purifier_enabled = false;
  }
  if (server_.hasArg("clear_purifier_token")) {
    std::memset(s.purifier_token, 0, sizeof(s.purifier_token));
    s.purifier_enabled = false;
  }
  if (server_.hasArg("clear_docker_token")) {
    std::memset(s.docker_token, 0, sizeof(s.docker_token));
  }
  if (server_.hasArg("clear_transmission_password")) {
    std::memset(s.transmission_password, 0, sizeof(s.transmission_password));
  }
  if (server_.hasArg("clear_opencode_token")) {
    std::memset(s.opencode_token, 0, sizeof(s.opencode_token));
  }

  s.rotation_enabled = server_.hasArg("rotation_enabled");
  s.note_enabled = server_.hasArg("note_enabled");
  s.docker_enabled = server_.hasArg("docker_enabled");
  s.transmission_enabled = server_.hasArg("transmission_enabled");
  s.opencode_enabled = server_.hasArg("opencode_enabled");
  s.schedule.enabled = server_.hasArg("schedule_enabled");

  copy_arg(server_.arg("note"), s.note, sizeof(s.note));
  if (server_.hasArg("bright")) {
    uint8_t bright = 0;
    if (parse_percent_arg(server_.arg("bright"), bright)) s.brightness = bright;
  }
  if (server_.hasArg("evening_brightness")) {
    uint8_t bright = 0;
    if (parse_percent_arg(server_.arg("evening_brightness"), bright)) {
      s.evening_brightness = bright;
    }
  }
  if (server_.hasArg("night_brightness")) {
    uint8_t bright = 0;
    if (parse_percent_arg(server_.arg("night_brightness"), bright)) {
      s.night_brightness = bright;
    }
  }
  if (server_.hasArg("backlight_pwm_hz")) {
    uint16_t hz = 0;
    if (parse_interval_arg(server_.arg("backlight_pwm_hz"), hz)) {
      s.backlight_pwm_hz = hz;
    }
  }
  if (server_.hasArg("backlight_min_duty")) {
    uint8_t duty = 0;
    if (parse_percent_arg(server_.arg("backlight_min_duty"), duty)) {
      s.backlight_min_duty = duty;
    }
  }
  s.auto_ota = server_.hasArg("auto_ota");
  s.weather_enabled = server_.hasArg("weather_enabled");
  const int date_format = server_.arg("date_format").toInt();
  if (date_format >= 0 && date_format <= 2) {
    s.date_format = static_cast<DateFormat>(date_format);
  }
}

String WebServerService::config_page(const String& message,
                                     const Settings* values,
                                     const char* focus_id) {
  Settings fallback;
  if (values == nullptr) fallback = settings_.get();
  const Settings& s = values != nullptr ? *values : fallback;
  auto posted = [this](const char* name, const String& fallback_value) {
    return server_.hasArg(name) ? server_.arg(name) : fallback_value;
  };
  const AppState state = g_state.snapshot();
  char evening[8];
  char night[8];
  char day[8];
  format_hhmm(s.schedule.evening_min, evening, sizeof(evening));
  format_hhmm(s.schedule.night_min, night, sizeof(night));
  format_hhmm(s.schedule.day_min, day, sizeof(day));
  char selected[224] = {};
  if (server_.hasArg("docker_selected")) {
    std::snprintf(selected, sizeof(selected), "%s",
                  server_.arg("docker_selected").c_str());
  } else {
    format_docker_selection(s, selected, sizeof(selected));
  }
  char safe_docker_url[160] = {};
  char safe_transmission_url[160] = {};
  char safe_opencode_url[160] = {};
  redact_url_for_display(s.docker_url, safe_docker_url,
                         sizeof(safe_docker_url));
  redact_url_for_display(s.transmission_url, safe_transmission_url,
                         sizeof(safe_transmission_url));
  redact_url_for_display(s.opencode_url, safe_opencode_url,
                         sizeof(safe_opencode_url));

  String h = page_head("tablo config");
  h += "<div class=hero><div><h1>tablo</h1><p class=sub>"
       "Настройки дисплея и внешних сервисов. Сохраняются в NVS и "
       "применяются после перезагрузки. URL с логином/паролем в адресе "
       "не поддерживаются.</p></div><span class=badge>";
  h += esc(state.fw_version[0] ? state.fw_version : "dev");
  h += "</span></div>";
  if (s.brightness == 0) {
    h += "<div class=warning><b>Подсветка выключена.</b> "
         "Задайте 1–100% в разделе «Экран и яркость» и нажмите "
         "«Сохранить и перезагрузить».</div>";
  }
  if (message.length()) h += "<p class=err>" + esc(message) + "</p>";
  h += "<form method=post action=/config>";
  h += "<input type=hidden name=csrf value=\"";
  h += csrf_token_;
  h += "\">";

  String bright_text = posted("bright", String(s.brightness));
  String evening_bright_text =
      posted("evening_brightness", String(s.evening_brightness));
  String night_bright_text =
      posted("night_brightness", String(s.night_brightness));
  String pwm_text = posted("backlight_pwm_hz", String(s.backlight_pwm_hz));
  String min_duty_text =
      posted("backlight_min_duty", String(s.backlight_min_duty));
  String rotation_text =
      posted("rotation_interval_s", String(s.rotation_interval_s));
  String display_summary = bright_text + "% / " + evening_bright_text +
                           "% / " + night_bright_text + "% · ШИМ " +
                           pwm_text + " Гц";
  section_start(h, "display", "Экран и яркость", display_summary, focus_id,
                message, true);
  h += "<div class=grid>";
  field(h, "Яркость, % (0 — выключить, 1..100)", "bright",
        bright_text.c_str(), "number", nullptr, "min=0 max=100");
  field(h, "Яркость вечера, %", "evening_brightness",
        evening_bright_text.c_str(), "number", nullptr, "min=0 max=100");
  field(h, "Яркость ночи, %", "night_brightness",
        night_bright_text.c_str(), "number", nullptr, "min=0 max=100");
  field(h, "Частота ШИМ подсветки, Гц (100..20000)", "backlight_pwm_hz",
        pwm_text.c_str(), "number", nullptr, "min=100 max=20000");
  field(h, "Мин. скважность подсветки, % (1..100)", "backlight_min_duty",
        min_duty_text.c_str(), "number", nullptr, "min=1 max=100");
  field(h, "Ротация, секунд (10..300)", "rotation_interval_s",
        rotation_text.c_str(), "number");
  h += "</div>";
  h += "<label class=check><input type=checkbox name=rotation_enabled ";
  if (s.rotation_enabled) h += "checked";
  h += "> Автопереключение главных экранов</label>";
  h += "<label class=field><span>Формат даты</span>"
       "<select name=date_format>";
  for (int i = 0; i < 3; ++i) {
    h += "<option value=";
    h += i;
    if (i == static_cast<int>(s.date_format)) h += " selected";
    h += ">";
    h += esc(date_format_label(static_cast<DateFormat>(i)));
    h += "</option>";
  }
  h += "</select></label>";
  h += "<label class=check><input type=checkbox name=note_enabled ";
  if (s.note_enabled) h += "checked";
  h += "> Заметка на главном экране</label>";
  h += "<div class=grid>";
  field(h, "Заметка", "note", s.note);
  h += "</div><p class=muted>0% выключает подсветку. Вернуть экран можно "
       "здесь: задайте 1–100% и сохраните. ШИМ по умолчанию 1 кГц; "
       "15–20 кГц убирают писк, но на части плат подсветка гаснет ниже "
       "минимальной скважности.</p></div></details>";

  String evening_text = posted("evening_start", String(evening));
  String night_text = posted("night_start", String(night));
  String day_text = posted("day_start", String(day));
  String schedule_summary =
      day_text + " / " + evening_text + " / " + night_text;
  section_start(h, "schedule", "Расписание", schedule_summary, focus_id,
                message);
  h += "<label class=check><input type=checkbox name=schedule_enabled ";
  if (s.schedule.enabled) h += "checked";
  h += "> Автоматически переключать вечер/ночь/день</label><div class=grid>";
  field(h, "Вечер, HH:MM", "evening_start", evening_text.c_str());
  field(h, "Ночь, HH:MM", "night_start", night_text.c_str());
  field(h, "День, HH:MM", "day_start", day_text.c_str());
  h += "</div><p class=muted>Порядок: день &lt; вечер &lt; ночь. "
       "Яркость режимов задаётся в разделе «Экран и яркость».</p>"
       "</div></details>";

  section_start(h, "network", "Сеть и доступ",
                "Wi-Fi, вход, часовой пояс", focus_id, message);
  h += "<p class=muted>Пароль Wi-Fi оставьте пустым, чтобы не менять. "
       "Для открытой сети отметьте удаление пароля.</p>"
       "<div class=grid>";
  field(h, "SSID", "wifi_ssid", s.wifi_ssid);
  field(h, "Пароль Wi-Fi", "wifi_pass", "", "password");
  field(h, "HTTP Basic user", "admin_user", s.admin_user);
  field(h, "HTTP Basic password", "admin_pass", "", "password");
  field(h, "Часовой пояс (POSIX TZ)", "tz", s.timezone);
  h += "</div>";
  h += "<label class=check><input type=checkbox name=clear_wifi_pass ";
  if (server_.hasArg("clear_wifi_pass")) h += "checked";
  h += "> Удалить пароль Wi-Fi (открытая сеть)</label>";
  h += "</div></details>";

  section_start(h, "weather", "Погода и AQI", "Open-Meteo", focus_id,
                message);
  h += "<label class=check><input type=checkbox name=weather_enabled ";
  if (s.weather_enabled) h += "checked";
  h += "> Загружать погоду и AQI</label><div class=grid>";
  field(h, "Широта", "wx_lat", s.weather_lat);
  field(h, "Долгота", "wx_lon", s.weather_lon);
  h += "</div></div></details>";

  section_start(h, "purifier", "Очиститель Xiaomi", "miIO", focus_id,
                message);
  h += "<label class=check><input type=checkbox name=purifier_enabled ";
  if (s.purifier_enabled) h += "checked";
  h += "> Опрашивать очиститель</label><div class=grid>";
  field(h, "IP-адрес", "purifier_ip", s.purifier_ip, "text", "192.0.2.50");
  field(h, "Токен (32 hex)", "purifier_token", "", "password",
        s.purifier_token[0] ? "задан, пусто — не менять" : "32 hex-символа");
  h += "<label class=check><input type=checkbox name=clear_purifier_token ";
  if (server_.hasArg("clear_purifier_token")) h += "checked";
  h += "> Удалить токен очистителя</label>";
  String purifier_interval_text =
      posted("purifier_interval_s", String(s.purifier_interval_s));
  field(h, "Интервал, секунд (60..3600)", "purifier_interval_s",
        purifier_interval_text.c_str(), "number");
  h += "</div><p class=muted>Пустое поле токена сохраняет текущее значение."
       "</p>";
  const ExternalInfo& external = state.external;
  if (external.status[0] != '\0') {
    h += "<p class=muted>Статус: ";
    h += esc(external.status);
    if (external.valid && external.pm25 >= 0) {
      h += ", PM2.5 ";
      h += String(static_cast<int>(external.pm25));
      h += " мкг/м3";
    }
    h += "</p>";
  }
  h += "</div></details>";

  section_start(h, "docker", "Docker", "Engine API", focus_id, message);
  h += "<label class=check><input type=checkbox name=docker_enabled ";
  if (s.docker_enabled) h += "checked";
  h += "> Показывать контейнеры и CPU/RAM</label><div class=grid>";
  field(h, "URL (http://host:2375)", "docker_url", safe_docker_url, "text",
        "http://192.0.2.10:2375");
  field(h, "Bearer-токен (необязательно)", "docker_token", "", "password",
        s.docker_token[0] ? "задан, пусто — не менять" : "необязательно");
  h += "<label class=check><input type=checkbox name=clear_docker_token ";
  if (server_.hasArg("clear_docker_token")) h += "checked";
  h += "> Удалить токен Docker</label>";
  String docker_interval_text =
      posted("docker_interval_s", String(s.docker_interval_s));
  field(h, "Интервал, секунд (30..3600)", "docker_interval_s",
        docker_interval_text.c_str(), "number");
  field(h, "Контейнеры на дашборде", "docker_selected", selected, "text",
        "имена через запятую; пусто — первые 6");
  h += "</div><p class=muted>CPU/RAM считаются по видимым контейнерам. "
       "Если socket-proxy закрывает /stats, ресурсы будут показаны как «—»."
       "</p></div></details>";

  section_start(h, "transmission", "Transmission", "RPC", focus_id,
                message);
  h += "<label class=check><input type=checkbox name=transmission_enabled ";
  if (s.transmission_enabled) h += "checked";
  h += "> Показывать скорость, очередь и активный торрент</label>"
       "<div class=grid>";
  field(h, "URL RPC", "transmission_url", safe_transmission_url, "text",
        "http://192.0.2.11:9091/transmission/rpc");
  field(h, "Пользователь", "transmission_user", s.transmission_user);
  field(h, "Пароль", "transmission_password", "", "password",
        s.transmission_password[0] ? "задан, пусто — не менять" : "необязательно");
  h += "<label class=check><input type=checkbox name=clear_transmission_password ";
  if (server_.hasArg("clear_transmission_password")) h += "checked";
  h += "> Удалить пароль Transmission</label>";
  String transmission_interval_text =
      posted("transmission_interval_s", String(s.transmission_interval_s));
  field(h, "Интервал, секунд (10..600)", "transmission_interval_s",
        transmission_interval_text.c_str(), "number");
  h += "</div><p class=muted>Basic Auth и X-Transmission-Session-Id "
       "обрабатываются автоматически.</p></div></details>";

  section_start(h, "opencode", "OpenCode", "status proxy", focus_id,
                message);
  h += "<label class=check><input type=checkbox name=opencode_enabled ";
  if (s.opencode_enabled) h += "checked";
  h += "> Показывать статус OpenCode</label><div class=grid>";
  field(h, "URL локального прокси", "opencode_url", safe_opencode_url, "text",
        "http://192.0.2.13:8099/status");
  field(h, "Bearer-токен", "opencode_token", "", "password",
        s.opencode_token[0] ? "задан, пусто — не менять" : "необязательно");
  h += "<label class=check><input type=checkbox name=clear_opencode_token ";
  if (server_.hasArg("clear_opencode_token")) h += "checked";
  h += "> Удалить токен OpenCode</label>";
  String opencode_interval_text =
      posted("opencode_interval_s", String(s.opencode_interval_s));
  field(h, "Интервал, секунд (30..3600)", "opencode_interval_s",
        opencode_interval_text.c_str(), "number");
  h += "</div><p class=muted>Компактный JSON от локального прокси; формат — "
       "в docs/EXTERNAL_DATA.md, готовый прокси — "
       "scripts/opencode_status_proxy.py.</p></div></details>";

  section_start(h, "icmp", "ICMP-пинги", "GW / VPS / DNS", focus_id,
                message);
  h += "<div class=grid>";
  field(h, "GW", "ping_gw", s.ping_gw);
  field(h, "VPS", "ping_vps", s.ping_vps);
  field(h, "DNS", "ping_dns", s.ping_dns);
  h += "</div></div></details>";

  section_start(h, "ota", "OTA и обновления", "GitHub Pages", focus_id,
                message);
  field(h, "Manifest URL", "ota_url", s.ota_manifest_url);
  h += "<label class=check><input type=checkbox name=auto_ota ";
  if (s.auto_ota) h += "checked";
  h += "> Автоматически проверять OTA</label></div></details>";

  h += "<div class=actions><button type=submit>"
       "Сохранить и перезагрузить</button></div></form>";
  if (valid_focus_id(focus_id)) {
    h += "<script>const target=document.getElementById('";
    h += focus_id;
    h += "');if(target){target.open=true;"
         "target.scrollIntoView({block:'start'});}</script>";
  }
  h += page_foot("HTTP Basic передаётся по локальной сети без шифрования. "
                 "Не используйте этот интерфейс в недоверенной сети.");
  return h;
}

String WebServerService::update_page(const String& message) const {
  String h = page_head("tablo update");
  h += "<h1>Обновление прошивки</h1><p>Загрузите <code>firmware.bin</code> из CI "
       "или локальной сборки. На время записи подсветка выключается, LVGL "
       "приостанавливается.</p>";
  if (message.length()) h += "<p class=ok>" + esc(message) + "</p>";
  h += "<section><form method=post action=/update enctype=multipart/form-data>"
       "<input type=hidden name=csrf value=\"";
  h += csrf_token_;
  h += "\">"
       "<input type=file name=firmware accept='.bin,application/octet-stream' required>"
       "<button type=submit>Загрузить и перезагрузить</button></form></section>";
  h += "<p><a class=btn href=/logs>Логи</a>";
  if (!rescue_mode_) h += "<a class=btn href=/config>Настройки</a>";
  h += "</p>";
  h += page_foot("Разделы OTA: ota_0 / ota_1 по ~5.94 MB.");
  return h;
}

void WebServerService::handle_config_get() {
  apply_page_security_headers(server_);
  if (!authorized()) {
    send_auth_required();
    return;
  }
  server_.send(200, "text/html; charset=utf-8", config_page());
}

void WebServerService::handle_config_post() {
  apply_page_security_headers(server_);
  if (!authorized()) {
    send_auth_required();
    return;
  }
  if (!same_origin_request() || !validate_csrf()) {
    server_.send(403, "text/plain; charset=utf-8", "CSRF check failed");
    return;
  }
  const int content_length = server_.clientContentLength();
  if (content_length < 0) {
    // Chunked/unknown bodies are already rejected by lib/WebServer, but keep
    // an explicit guard here: clientContentLength() is negative in that case.
    server_.send(411, "text/plain; charset=utf-8", "Length Required");
    return;
  }
  if (static_cast<size_t>(content_length) > kMaxConfigBodyBytes) {
    server_.send(413, "text/plain; charset=utf-8", "Request body too large");
    return;
  }

  Settings s = settings_.get();
  // Single form copy/parse for all submitted fields; validation below only
  // checks the raw arguments and adjusts strict/typed fields (intervals,
  // schedule, docker selection) before saving.
  apply_config_form(s);
  auto fail = [&](const char* focus, const char* message) {
    server_.send(400, "text/html; charset=utf-8",
                 config_page(message, &s, focus));
  };
  const String wifi_ssid = server_.arg("wifi_ssid");
  const String wifi_pass = server_.arg("wifi_pass");
  const String admin_user = server_.arg("admin_user");
  const String admin_pass = server_.arg("admin_pass");
  const String timezone = server_.arg("tz");
  const String weather_lat = server_.arg("wx_lat");
  const String weather_lon = server_.arg("wx_lon");
  const String ping_gw = server_.arg("ping_gw");
  const String ping_vps = server_.arg("ping_vps");
  const String ping_dns = server_.arg("ping_dns");
  const String ota_url = server_.arg("ota_url");
  if (!arg_fits(wifi_ssid, sizeof(s.wifi_ssid)) ||
      !arg_fits(wifi_pass, sizeof(s.wifi_password)) ||
      !arg_fits(admin_user, sizeof(s.admin_user)) ||
      !arg_fits(admin_pass, sizeof(s.admin_password)) ||
      !arg_fits(timezone, sizeof(s.timezone)) ||
      !arg_fits(weather_lat, sizeof(s.weather_lat)) ||
      !arg_fits(weather_lon, sizeof(s.weather_lon)) ||
      !arg_fits(ping_gw, sizeof(s.ping_gw)) ||
      !arg_fits(ping_vps, sizeof(s.ping_vps)) ||
      !arg_fits(ping_dns, sizeof(s.ping_dns)) ||
      !arg_fits(ota_url, sizeof(s.ota_manifest_url))) {
    fail("network", "Поле настроек слишком длинное");
    return;
  }
  if (has_control_chars(wifi_ssid) || has_control_chars(wifi_pass) ||
      has_control_chars(admin_user) || has_control_chars(admin_pass) ||
      has_control_chars(timezone) || has_control_chars(ping_gw) ||
      has_control_chars(ping_vps) || has_control_chars(ping_dns) ||
      has_control_chars(ota_url)) {
    fail("network", "Недопустимые управляющие символы");
    return;
  }
  if (admin_user.indexOf(':') >= 0) {
    fail("network", "Имя администратора не должно содержать ':'");
    return;
  }
  if (!valid_coordinate(weather_lat, -90.0, 90.0) ||
      !valid_coordinate(weather_lon, -180.0, 180.0) ||
      (weather_lat.length() == 0) != (weather_lon.length() == 0)) {
    fail("weather",
         "Координаты погоды: число, широта -90..90, долгота -180..180");
    return;
  }
  if (ota_url.length() != 0 &&
      (!ota_url.startsWith("https://") ||
       !settings_valid_url(ota_url.c_str()))) {
    fail("ota", "Manifest URL должен быть https://");
    return;
  }

  const String purifier_ip = server_.arg("purifier_ip");
  const String purifier_token = server_.arg("purifier_token");
  if (purifier_ip.length() > sizeof(s.purifier_ip) - 1 ||
      purifier_token.length() > sizeof(s.purifier_token) - 1 ||
      has_control_chars(purifier_ip) || has_control_chars(purifier_token)) {
    fail("purifier", "Очиститель: слишком длинный IP или токен");
    return;
  }

  const String docker_url = server_.arg("docker_url");
  const String docker_token = server_.arg("docker_token");
  const String docker_selected = server_.arg("docker_selected");
  if (!arg_fits(docker_url, sizeof(s.docker_url)) ||
      !arg_fits(docker_token, sizeof(s.docker_token)) ||
      !arg_fits(docker_selected, 224)) {
    fail("docker", "Docker: слишком длинный адрес, список или токен");
    return;
  }
  if (has_control_chars(docker_url) || has_control_chars(docker_token) ||
      has_control_chars(docker_selected)) {
    fail("docker", "Docker: недопустимые управляющие символы");
    return;
  }

  const String transmission_url = server_.arg("transmission_url");
  const String transmission_user = server_.arg("transmission_user");
  const String transmission_password = server_.arg("transmission_password");
  if (!arg_fits(transmission_url, sizeof(s.transmission_url)) ||
      !arg_fits(transmission_user, sizeof(s.transmission_user)) ||
      !arg_fits(transmission_password, sizeof(s.transmission_password))) {
    fail("transmission", "Transmission: слишком длинный адрес или логин/пароль");
    return;
  }
  if (has_control_chars(transmission_url) ||
      has_control_chars(transmission_user) ||
      has_control_chars(transmission_password)) {
    fail("transmission", "Transmission: недопустимые управляющие символы");
    return;
  }

  const String opencode_url = server_.arg("opencode_url");
  const String opencode_token = server_.arg("opencode_token");
  if (!arg_fits(opencode_url, sizeof(s.opencode_url)) ||
      !arg_fits(opencode_token, sizeof(s.opencode_token))) {
    fail("opencode", "OpenCode: слишком длинный адрес или токен");
    return;
  }
  if (has_control_chars(opencode_url) || has_control_chars(opencode_token)) {
    fail("opencode", "OpenCode: недопустимые управляющие символы");
    return;
  }

  char selection_error[192] = {};
  if (!parse_docker_selection(docker_selected.c_str(), s, selection_error,
                              sizeof(selection_error))) {
    fail("docker", selection_error);
    return;
  }

  auto parse_interval = [&](const char* arg, const char* section,
                            const char* label, uint16_t& out) {
    if (!server_.hasArg(arg)) return true;
    if (!parse_interval_arg(server_.arg(arg), out)) {
      char message[112];
      std::snprintf(message, sizeof(message),
                    "%s: введите целое число секунд 1..65535", label);
      fail(section, message);
      return false;
    }
    return true;
  };
  if (!parse_interval("rotation_interval_s", "display", "Ротация",
                      s.rotation_interval_s) ||
      !parse_interval("purifier_interval_s", "purifier", "Очиститель",
                      s.purifier_interval_s) ||
      !parse_interval("docker_interval_s", "docker", "Docker",
                      s.docker_interval_s) ||
      !parse_interval("transmission_interval_s", "transmission",
                      "Transmission", s.transmission_interval_s) ||
      !parse_interval("opencode_interval_s", "opencode", "OpenCode",
                      s.opencode_interval_s)) {
    return;
  }

  const String evening_start = server_.arg("evening_start");
  const String night_start = server_.arg("night_start");
  const String day_start = server_.arg("day_start");
  uint16_t evening_min = 0;
  uint16_t night_min = 0;
  uint16_t day_min = 0;
  if (!parse_hhmm(evening_start.c_str(), evening_min) ||
      !parse_hhmm(night_start.c_str(), night_min) ||
      !parse_hhmm(day_start.c_str(), day_min)) {
    fail("schedule", "Расписание: укажите время как HH:MM");
    return;
  }
  NightSchedule parsed_schedule{};
  parsed_schedule.enabled = s.schedule.enabled;
  parsed_schedule.evening_min = evening_min;
  parsed_schedule.night_min = night_min;
  parsed_schedule.day_min = day_min;
  if (s.schedule.enabled && !night_schedule_valid(parsed_schedule)) {
    fail("schedule", "Расписание: порядок день < вечер < ночь");
    return;
  }
  s.schedule = parsed_schedule;

  const String note = server_.arg("note");
  if (!arg_fits(note, sizeof(s.note)) || has_control_chars(note)) {
    fail("display", "Заметка слишком длинная или содержит управляющие символы");
    return;
  }

  if (server_.hasArg("bright")) {
    uint8_t bright = 0;
    if (!parse_percent_arg(server_.arg("bright"), bright)) {
      fail("display", "Яркость: введите целое число 0..100");
      return;
    }
  }
  if (server_.hasArg("evening_brightness")) {
    uint8_t evening_bright = 0;
    if (!parse_percent_arg(server_.arg("evening_brightness"),
                           evening_bright)) {
      fail("display", "Яркость вечера: введите целое число 0..100");
      return;
    }
  }
  if (server_.hasArg("night_brightness")) {
    uint8_t night_bright = 0;
    if (!parse_percent_arg(server_.arg("night_brightness"), night_bright)) {
      fail("display", "Яркость ночи: введите целое число 0..100");
      return;
    }
  }
  if (server_.hasArg("backlight_pwm_hz")) {
    uint16_t hz = 0;
    if (!parse_interval_arg(server_.arg("backlight_pwm_hz"), hz) ||
        hz < 100 || hz > 20000) {
      fail("display",
           "Частота ШИМ подсветки: введите целое число 100..20000 Гц");
      return;
    }
  }
  if (server_.hasArg("backlight_min_duty")) {
    uint8_t duty = 0;
    if (!parse_percent_arg(server_.arg("backlight_min_duty"), duty) ||
        duty < 1) {
      fail("display",
           "Мин. скважность подсветки: введите целое число 1..100%");
      return;
    }
  }

  if (s.admin_user[0] == '\0' || s.admin_password[0] == '\0') {
    fail("network", "Логин и пароль не могут быть пустыми");
    return;
  }
  if (std::strlen(s.admin_password) < 8 ||
      std::strcmp(s.admin_password, "change-me") == 0) {
    fail("network", "Пароль администратора — минимум 8 символов");
    return;
  }

  uint8_t purifier_token_bytes[kMiioTokenBytes] = {};
  if (s.purifier_ip[0] != '\0' && !miio_valid_ipv4(s.purifier_ip)) {
    fail("purifier", "Очиститель: IP должен быть в формате IPv4");
    return;
  }
  if (s.purifier_token[0] != '\0' &&
      !miio_parse_token(s.purifier_token, purifier_token_bytes)) {
    fail("purifier", "Очиститель: токен — ровно 32 hex-символа");
    return;
  }
  if (s.purifier_enabled &&
      (s.purifier_ip[0] == '\0' || s.purifier_token[0] == '\0')) {
    fail("purifier",
         "Очиститель: укажите IP и токен или снимите галочку");
    return;
  }

  char error[192] = {};
  if (!settings_validate_external(s, error, sizeof(error))) {
    fail(focus_for_validation_error(error), error);
    return;
  }

  if (!settings_.save_checked(s)) {
    server_.send(500, "text/html; charset=utf-8",
                 config_page("Не удалось сохранить настройки в NVS", &s));
    return;
  }
  LOGI("web: config saved, rebooting");
  server_.send(200, "text/html; charset=utf-8",
               "<!doctype html><meta charset=utf-8><meta http-equiv=refresh content='2;url=/config'>"
               "<body style='background:#0b0f14;color:#e7edf5;font:18px system-ui;padding:40px'>"
               "Сохранено. Перезагрузка…</body>");
  delay(900);
  ESP.restart();
}

void WebServerService::handle_update_get() {
  apply_page_security_headers(server_);
  if (!authorized()) {
    send_auth_required();
    return;
  }
  server_.send(200, "text/html; charset=utf-8", update_page());
}

void WebServerService::handle_logs() {
  apply_page_security_headers(server_);
  if (!authorized()) {
    send_auth_required();
    return;
  }
  // Stream the ring line-by-line in small chunks so /logs has no static 16 KB
  // BSS buffer and the log mutex is held only while copying one line.
  const size_t count = log_count();
  server_.chunkResponseBegin("text/plain; charset=utf-8");
  char chunk[1024];
  size_t used = 0;
  for (size_t i = 0; i < count; ++i) {
    char line[192];
    const size_t len = log_line_copy(i, line, sizeof(line));
    if (len == 0) continue;
    if (used + len + 1 > sizeof(chunk)) {
      if (used > 0) server_.chunkWrite(chunk, used);
      used = 0;
    }
    if (used > 0) chunk[used++] = '\n';
    std::memcpy(chunk + used, line, len);
    used += len;
  }
  if (used > 0) server_.chunkWrite(chunk, used);
  server_.chunkResponseEnd();
}

void WebServerService::handle_upload_write() {
  watchdog_kick(WatchdogTask::Net);
  HTTPUpload& up = server_.upload();
  if (up.status == UPLOAD_FILE_START) {
    upload_allowed_ = authorized() && same_origin_request() && validate_csrf();
    upload_ok_ = false;
    upload_tracker_.reset();
    upload_started_ms_ = millis();
    if (!upload_allowed_) {
      LOGW("update: rejected (auth/origin/csrf)");
      abort_upload(true, false);
      return;
    }
    const int content_length = server_.clientContentLength();
    if (content_length <= 0 ||
        !upload_tracker_.begin(static_cast<size_t>(content_length),
                               kMaxUploadBytes)) {
      fail_upload("invalid Content-Length");
      return;
    }
    LOGI("update: upload start %s", log_safe(up.filename).c_str());
    upload_flash_locked_ = flash_try_lock();
    if (!upload_flash_locked_) {
      fail_upload("flash busy (OTA in progress)");
      return;
    }
    upload_paused_ = render_pause();
    if (!upload_paused_) {
      fail_upload("render did not pause");
      return;
    }
    if (!backlight_force_off()) {
      fail_upload("backlight did not turn off");
      return;
    }
    if (!Update.begin(UPDATE_SIZE_UNKNOWN)) {
      Update.printError(Serial);
      fail_upload("Update.begin failed");
      return;
    }
    upload_ok_ = true;
  } else if (up.status == UPLOAD_FILE_WRITE) {
    if (!upload_allowed_) {
      abort_upload(true, true);
      return;
    }
    if (!upload_tracker_.add_chunk(up.currentSize, kMaxUploadBytes)) {
      fail_upload("upload exceeds OTA slot");
      return;
    }
    const uint32_t elapsed_ms = millis() - upload_started_ms_;
    if (elapsed_ms > kUploadTimeoutMs) {
      fail_upload("upload timeout");
      return;
    }
    if (elapsed_ms > 5000U &&
        static_cast<uint64_t>(upload_tracker_.received_bytes()) * 1000U <
            static_cast<uint64_t>(kMinUploadBytesPerSecond) * elapsed_ms) {
      fail_upload("upload too slow");
      return;
    }
    if (upload_ok_ && Update.write(up.buf, up.currentSize) != up.currentSize) {
      Update.printError(Serial);
      fail_upload("Update.write failed");
      return;
    }
  } else if (up.status == UPLOAD_FILE_END) {
    if (up.totalSize > kMaxUploadBytes) {
      fail_upload("upload exceeds OTA slot");
      return;
    }
    if (!upload_tracker_.finish(up.totalSize, kMaxUploadBytes)) {
      fail_upload("upload size mismatch");
      return;
    }
    LOGI("update: upload end, %u bytes", static_cast<unsigned>(up.totalSize));
  } else if (up.status == UPLOAD_FILE_ABORTED) {
    LOGE("update: upload aborted by client");
    abort_upload(true, true);
  }
}

void WebServerService::handle_upload_done() {
  apply_page_security_headers(server_);
  if (!authorized()) {
    abort_upload(false, true);
    send_auth_required();
    return;
  }
  if (!validate_csrf()) {
    abort_upload(false, true);
    server_.send(403, "text/plain; charset=utf-8", "CSRF check failed");
    return;
  }
  const bool size_ok = upload_tracker_.ready();
  if (upload_allowed_ && upload_ok_ && size_ok && !Update.hasError() &&
      Update.end(true)) {
    LOGI("update: firmware written, rebooting");
    // Committed image: give it a fresh boot-guard budget (rescue exit) while
    // still relying on the 3-failure rule if the new image crashes.
    boot_guard_clear();
    if (upload_flash_locked_) {
      flash_unlock();
      upload_flash_locked_ = false;
    }
    upload_allowed_ = false;
    upload_ok_ = false;
    server_.send(200, "text/html; charset=utf-8",
                 "<!doctype html><meta charset=utf-8><body style='background:#0b0f14;"
                 "color:#e7edf5;font:18px system-ui;padding:40px'>Прошивка записана. "
                 "Перезагрузка…</body>");
    delay(800);
    ESP.restart();
    return;
  }
  abort_upload(false, true);
  server_.send(500, "text/html; charset=utf-8",
               update_page("Ошибка записи. Проверьте .bin и разделы OTA."));
}

}  // namespace tablo
