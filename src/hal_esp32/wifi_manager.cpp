#include "wifi_manager.h"

#include <Arduino.h>
#include <ESPmDNS.h>
#include <esp_random.h>
#include <cstring>

#include "core/settings_validate.h"
#include "watchdog.h"
#include "display.h"
#include "log_ring.h"
#include "net_auth.h"
#include "qemu.h"

namespace tablo {
namespace {
String html_escape(const String& in) {
  String out;
  out.reserve(in.length() + 16);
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

bool portal_same_origin(const String& origin, const String& host) {
  String request_host;
  if (!net_auth::parse_authority_host(host, request_host)) return false;
  String canonical = net_auth::normalize_host_token(WiFi.softAPIP().toString());
  if (canonical.length() == 0 || canonical == "0.0.0.0") {
    canonical = "192.168.4.1";
  }
  const String canonical_v6 =
      net_auth::normalize_host_token(WiFi.softAPlinkLocalIPv6().toString());
  const bool allowed =
      request_host.equalsIgnoreCase(canonical) ||
      (canonical_v6.length() != 0 && canonical_v6 != "::" &&
       canonical_v6 != "0:0:0:0:0:0:0:0" &&
       request_host.equalsIgnoreCase(canonical_v6));
  if (!allowed) return false;
  if (origin.length() == 0) return true;  // curl/API clients still need CSRF
  if (origin == "null") return false;
  const String origin_host = net_auth::origin_host(origin);
  if (origin_host.length() == 0) return false;
  return origin_host.equalsIgnoreCase(request_host);
}

String portal_page(const Settings& settings, const String& csrf_token,
                   const String& error = "") {
  String page;
  page.reserve(3200);
  page += F("<!doctype html><html lang=ru><head><meta charset=utf-8>"
            "<meta name=viewport content='width=device-width,initial-scale=1'>"
            "<title>tablo setup</title><style>"
            "body{margin:0;background:#0b0f14;color:#e7edf5;font:16px system-ui,sans-serif;"
            "display:flex;min-height:100vh;align-items:center;justify-content:center}"
            "main{width:min(440px,92vw);background:#111820;border:1px solid #24313d;"
            "border-radius:18px;padding:28px}h1{font-size:24px;margin:0 0 8px}"
            "p{color:#91a0b0;line-height:1.5}label{display:block;margin:18px 0 6px;color:#b8c5d3}"
            "input{width:100%;box-sizing:border-box;padding:12px;border-radius:10px;"
            "border:1px solid #2d3b49;background:#0b1118;color:#e7edf5;font-size:16px}"
            "button{margin-top:22px;width:100%;padding:13px;border:0;border-radius:10px;"
            "background:#4fc3f7;color:#021018;font-weight:700;font-size:16px}"
            ".err{color:#ff8a80;margin-top:14px}small{color:#637283}</style></head><body><main>"
            "<h1>tablo</h1><p>Подключите дисплей к Wi-Fi и задайте пароль администратора. "
            "После сохранения устройство перезагрузится.</p>");
  if (error.length()) {
    page += "<div class=err>" + html_escape(error) + "</div>";
  }
  page += "<form method=post action=/save>";
  page += "<input type=hidden name=csrf value=\"" + csrf_token + "\">";
  page += "<label>SSID</label><input name=ssid maxlength=32 autocomplete=off required value=\"" +
          html_escape(settings.wifi_ssid) + "\">";
  page += "<label>Пароль Wi-Fi</label><input name=pass type=password maxlength=64 "
          "placeholder='оставьте пустым, чтобы не менять'>";
  page += "<label>Admin user</label><input name=admin_user maxlength=31 required value=\"" +
          html_escape(settings.admin_user) + "\">";
  page += "<label>Admin password (мин. 8 символов)</label>"
          "<input name=admin_pass type=password maxlength=63 required>";
  page += "<button type=submit>Сохранить и перезагрузить</button></form>";
  page += F("<p><small>Пароль администратора нужен для /config, /update и /logs. "
            "Он хранится только в NVS устройства. Точка доступа Wi-Fi защищена "
            "WPA2 и случайным паролем, который показывается на экране.</small></p>");
  page += F("<p><small>В rescue-режиме recovery-сервер доступен на "
            "http://192.168.4.1:81/update — портал на :80 его не блокирует.</small></p>"
            "</main></body></html>");
  return page;
}

bool needs_admin_setup(const Settings& settings) {
  return settings.admin_user[0] == '\0' || settings.admin_password[0] == '\0' ||
         std::strlen(settings.admin_password) < 8 ||
         std::strcmp(settings.admin_password, "change-me") == 0;
}
}  // namespace

WifiManager::WifiManager(NvsSettings& settings) : settings_(settings) {
  uint32_t chip = static_cast<uint32_t>(ESP.getEfuseMac());
  snprintf(ap_ssid_, sizeof(ap_ssid_), "tablo-%04X", static_cast<unsigned>(chip & 0xFFFF));
  uint8_t random_bytes[16] = {};
  esp_fill_random(random_bytes, sizeof(random_bytes));
  ap_password_[0] = 't';
  for (size_t i = 0; i < sizeof(random_bytes); ++i) {
    snprintf(ap_password_ + 1 + i * 2, 3, "%02X", random_bytes[i]);
  }
  uint8_t token_bytes[16] = {};
  esp_fill_random(token_bytes, sizeof(token_bytes));
  for (size_t i = 0; i < sizeof(token_bytes); ++i) {
    snprintf(portal_token_ + i * 2, 3, "%02x", token_bytes[i]);
  }
}

void WifiManager::begin(bool allow_portal, bool portal_on_failure) {
  if (qemu_detected()) {
    // Espressif QEMU does not model the Wi-Fi PHY. The blocking first-run
    // SoftAP portal would never return, so keep the rest of the firmware
    // (LVGL, web server, net worker) running in offline mode instead.
    offline_ = true;
    LOGW("wifi: QEMU detected, Wi-Fi is unavailable, continuing offline");
    return;
  }

  const Settings settings = settings_.get();
  if (settings_need_setup(settings)) {
    if (allow_portal) {
      start_portal();
    } else {
      LOGW("wifi: setup required, rescue mode cannot connect");
    }
    return;
  }

  begin_station();
  for (int i = 0; i < 200 && !connected(); ++i) {
    delay(100);
    if (i > 0 && (i % 20) == 0) {
      LOGI("wifi: connecting to %s...", settings.wifi_ssid);
    }
  }
  if (connected()) {
    LOGI("wifi: connected, ip=%s rssi=%d", ip().c_str(), rssi());
    if (!mdns_started_ && MDNS.begin("tablo")) {
      MDNS.addService("http", "tcp", 80);
      mdns_started_ = true;
      LOGI("wifi: mDNS http://tablo.local");
    }
  } else {
    LOGW("wifi: connection failed, will retry in background");
    if (portal_on_failure && allow_portal) {
      LOGW("wifi: rescue fallback to setup portal");
      start_portal();
    }
  }
}

void WifiManager::begin_rescue() {
  if (qemu_detected()) {
    offline_ = true;
    LOGW("wifi: QEMU detected, recovery Wi-Fi is unavailable");
    return;
  }
  const Settings settings = settings_.get();
  if (!settings_need_setup(settings)) {
    begin_station();
    for (int i = 0; i < 100 && !connected(); ++i) {
      delay(100);
    }
    if (connected()) {
      LOGI("wifi: rescue connected, ip=%s", ip().c_str());
      if (!mdns_started_ && MDNS.begin("tablo")) {
        MDNS.addService("http", "tcp", 81);
        mdns_started_ = true;
      }
      return;
    }
  }
  LOGW("wifi: rescue starting non-blocking setup portal");
  start_portal_async(false);
}

void WifiManager::begin_station() {
  const Settings settings = settings_.get();
  WiFi.persistent(false);
  WiFi.mode(WIFI_STA);
  // Keep the radio awake so the web UI and OTA do not stall on modem sleep.
  WiFi.setSleep(false);
  WiFi.setAutoReconnect(true);
  WiFi.begin(settings.wifi_ssid, settings.wifi_password);
  last_retry_ms_ = millis();
}

void WifiManager::loop() {
  if (offline_) {
    return;
  }
  if (portal_active_) {
    portal_loop();
    return;
  }
  if (connected()) {
    if (!mdns_started_ && MDNS.begin("tablo")) {
      MDNS.addService("http", "tcp", 80);
      mdns_started_ = true;
    }
    return;
  }
  if (millis() - last_retry_ms_ > 30000) {
    last_retry_ms_ = millis();
    LOGW("wifi: reconnecting...");
    WiFi.reconnect();
  }
}

void WifiManager::start_portal() {
  start_portal_async(true);
  while (portal_active_) {
    watchdog_kick(WatchdogTask::Main);
    portal_loop();
  }
}

void WifiManager::start_portal_async(bool show_display) {
  LOGI("wifi: starting setup portal %s (WPA2)", ap_ssid_);
  if (show_display) {
    char hint[64];
    snprintf(hint, sizeof(hint), "pass: %s", ap_password_);
    display_show_message("Wi-Fi setup", ap_ssid_, hint);
  }

  WiFi.persistent(false);
  WiFi.mode(WIFI_OFF);
  delay(300);
  WiFi.mode(WIFI_AP);
  delay(300);
  if (!WiFi.softAP(ap_ssid_, ap_password_, 6, 0, 4)) {
    LOGE("wifi: softAP failed");
    return;
  }
  delay(200);
  dns_.start(53, "*", WiFi.softAPIP());
  portal_.on("/", HTTP_GET, [this]() { handle_root(); });
  portal_.on("/save", HTTP_POST, [this]() { handle_save(); });
  static const char* kPortalHeaders[] = {"Origin", "Sec-Fetch-Site"};
  portal_.collectHeaders(kPortalHeaders, 2);
  portal_.setRequestBodyLimit(16384);
  portal_.onNotFound([this]() {
    portal_.sendHeader("Location", "http://192.168.4.1/");
    portal_.send(302, "text/plain", "");
  });
  portal_.begin();
  portal_active_ = true;
  LOGI("wifi: portal ready at %s", WiFi.softAPIP().toString().c_str());
}

void WifiManager::portal_loop() {
  watchdog_kick_current();
  dns_.processNextRequest();
  portal_.handleClient();
  delay(2);
}

void WifiManager::handle_root() {
  portal_.send(200, "text/html; charset=utf-8",
               portal_page(settings_.get(), portal_token_));
}

void WifiManager::handle_save() {
  const String fetch_site = portal_.header("Sec-Fetch-Site");
  if ((fetch_site.length() != 0 && fetch_site != "same-origin" &&
       fetch_site != "none") ||
      !portal_same_origin(portal_.header("Origin"), portal_.hostHeader()) ||
      !net_auth::constant_time_equals(portal_.arg("csrf"), portal_token_)) {
    portal_.send(403, "text/plain; charset=utf-8", "CSRF check failed");
    return;
  }
  Settings settings = settings_.get();
  String ssid = portal_.arg("ssid");
  String pass = portal_.arg("pass");
  String admin_user = portal_.arg("admin_user");
  String admin_pass = portal_.arg("admin_pass");
  ssid.trim();
  admin_user.trim();

  if (ssid.length() > sizeof(settings.wifi_ssid) - 1 ||
      pass.length() > sizeof(settings.wifi_password) - 1 ||
      admin_user.length() > sizeof(settings.admin_user) - 1 ||
      admin_pass.length() > sizeof(settings.admin_password) - 1) {
    portal_.send(400, "text/html; charset=utf-8",
                 portal_page(settings, portal_token_, "Поле слишком длинное"));
    return;
  }
  if (ssid.indexOf('\r') >= 0 || ssid.indexOf('\n') >= 0 ||
      pass.indexOf('\r') >= 0 || pass.indexOf('\n') >= 0 ||
      admin_user.indexOf('\r') >= 0 || admin_user.indexOf('\n') >= 0 ||
      admin_pass.indexOf('\r') >= 0 || admin_pass.indexOf('\n') >= 0 ||
      admin_user.indexOf(':') >= 0) {
    portal_.send(400, "text/html; charset=utf-8",
                 portal_page(settings, portal_token_,
                             "Недопустимые символы в полях"));
    return;
  }

  if (ssid.length() == 0) {
    portal_.send(400, "text/html; charset=utf-8",
                 portal_page(settings, portal_token_, "Укажите SSID"));
    return;
  }
  if (admin_user.length() == 0) {
    portal_.send(400, "text/html; charset=utf-8",
                 portal_page(settings, portal_token_, "Укажите admin user"));
    return;
  }
  if (admin_pass.length() == 0 && needs_admin_setup(settings)) {
    portal_.send(400, "text/html; charset=utf-8",
                 portal_page(settings, portal_token_, "Задайте пароль администратора (мин. 8 символов)"));
    return;
  }
  if (admin_pass.length() > 0 && admin_pass.length() < 8) {
    portal_.send(400, "text/html; charset=utf-8",
                 portal_page(settings, portal_token_, "Пароль администратора — минимум 8 символов"));
    return;
  }

  const bool ssid_changed =
      std::strcmp(ssid.c_str(), settings.wifi_ssid) != 0;
  std::strncpy(settings.wifi_ssid, ssid.c_str(), sizeof(settings.wifi_ssid) - 1);
  settings.wifi_ssid[sizeof(settings.wifi_ssid) - 1] = '\0';
  if (pass.length() > 0) {
    std::strncpy(settings.wifi_password, pass.c_str(), sizeof(settings.wifi_password) - 1);
    settings.wifi_password[sizeof(settings.wifi_password) - 1] = '\0';
  } else if (ssid_changed) {
    // Empty password for a newly selected SSID means an open network.
    settings.wifi_password[0] = '\0';
  }
  std::strncpy(settings.admin_user, admin_user.c_str(), sizeof(settings.admin_user) - 1);
  settings.admin_user[sizeof(settings.admin_user) - 1] = '\0';
  if (admin_pass.length() > 0) {
    std::strncpy(settings.admin_password, admin_pass.c_str(),
                 sizeof(settings.admin_password) - 1);
    settings.admin_password[sizeof(settings.admin_password) - 1] = '\0';
  }
  if (needs_admin_setup(settings)) {
    portal_.send(400, "text/html; charset=utf-8",
                 portal_page(settings, portal_token_, "Слабый пароль администратора"));
    return;
  }
  if (!settings_.save_checked(settings)) {
    portal_.send(500, "text/html; charset=utf-8",
                 portal_page(settings, portal_token_, "Не удалось сохранить настройки в NVS"));
    return;
  }
  LOGI("wifi: setup saved for %s, rebooting", settings.wifi_ssid);
  portal_.send(200, "text/html; charset=utf-8",
               "<!doctype html><meta charset=utf-8><body style='background:#0b0f14;color:#e7edf5;"
               "font:18px system-ui;padding:40px'>Сохранено. Перезагрузка…</body>");
  delay(900);
  ESP.restart();
}

bool WifiManager::connected() const {
  return !offline_ && WiFi.status() == WL_CONNECTED;
}

String WifiManager::ip() const {
  return connected() ? WiFi.localIP().toString() : String("0.0.0.0");
}

int WifiManager::rssi() const {
  return connected() ? WiFi.RSSI() : 0;
}

}  // namespace tablo
