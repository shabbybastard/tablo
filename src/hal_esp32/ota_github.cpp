#include "ota_github.h"

#include <Arduino.h>
#include <HTTPClient.h>
#include <Update.h>
#include <WiFiClientSecure.h>
#include <esp_ota_ops.h>
#include <mbedtls/sha256.h>

#include <cstring>

#include "backlight.h"
#include "boot_guard.h"
#include "core/settings_validate.h"
#include "core/state_store.h"
#include "core/version.h"
#include "flash_guard.h"
#include "http_client.h"
#include "log_ring.h"
#include "render.h"
#include "settings_nvs.h"
#include "watchdog.h"

namespace tablo {
namespace {
void publish_ota(const OtaInfo& ota) { g_state.update_ota(ota); }

void sha_to_hex(const unsigned char digest[32], char out[65]) {
  static const char* hex = "0123456789abcdef";
  for (int i = 0; i < 32; ++i) {
    out[i * 2] = hex[(digest[i] >> 4) & 0xF];
    out[i * 2 + 1] = hex[digest[i] & 0xF];
  }
  out[64] = '\0';
}

char ascii_lower(char c) {
  return (c >= 'A' && c <= 'Z') ? static_cast<char>(c - 'A' + 'a') : c;
}

bool equal_hex(const char* a, const char* b) {
  if (!a || !b || std::strlen(a) != 64 || std::strlen(b) != 64) return false;
  unsigned char diff = 0;
  for (int i = 0; i < 64; ++i) {
    diff |= static_cast<unsigned char>(ascii_lower(a[i])) ^
            static_cast<unsigned char>(ascii_lower(b[i]));
  }
  return diff == 0;
}
}  // namespace

bool ota_confirm_pending(NvsSettings& settings) {
  const esp_partition_t* running = esp_ota_get_running_partition();
  esp_ota_img_states_t ota_state = ESP_OTA_IMG_UNDEFINED;
  const esp_err_t state_err =
      running != nullptr
          ? esp_ota_get_state_partition(running, &ota_state)
          : ESP_FAIL;
  if (state_err != ESP_OK) {
    if (settings.migration_deferred()) {
      LOGE("ota: cannot read image state, NVS migration stays deferred");
      return false;
    }
    return true;
  }
  if (ota_state == ESP_OTA_IMG_PENDING_VERIFY) {
    const esp_err_t result = esp_ota_mark_app_valid_cancel_rollback();
    if (result != ESP_OK) {
      LOGE("ota: failed to confirm image (%d)", static_cast<int>(result));
      return false;
    }
    LOGI("ota: image confirmed after self-test");
  }
  return settings.confirm_migration();
}

bool ota_check_manifest(const Settings& settings, ManifestInfo& manifest, OtaInfo& ota) {
  ota.checked = true;
  ota.error = true;
  if (settings.ota_manifest_url[0] == '\0') {
    snprintf(ota.status, sizeof(ota.status), "URL манифеста не задан");
    LOGW("ota: manifest URL is empty");
    return false;
  }
  if (!String(settings.ota_manifest_url).startsWith("https://")) {
    snprintf(ota.status, sizeof(ota.status), "Manifest URL должен быть https");
    ota.available = false;
    LOGW("ota: manifest URL must be https");
    return false;
  }
  HttpRequestOptions manifest_options;
  manifest_options.max_body = 8192;
  manifest_options.allow_redirects = false;
  HttpResponse response;
  if (!http_request(settings.ota_manifest_url, manifest_options, response) ||
      response.status != 200) {
    snprintf(ota.status, sizeof(ota.status), "Манифест недоступен (%d)", response.status);
    ota.available = false;
    LOGW("ota: manifest check failed, status=%d", response.status);
    return false;
  }
  ManifestInfo parsed;
  if (!parse_manifest(response.body.c_str(), response.body.length(), parsed)) {
    snprintf(ota.status, sizeof(ota.status), "Некорректный manifest.json");
    ota.available = false;
    LOGW("ota: invalid manifest (%u bytes)", static_cast<unsigned>(response.body.length()));
    return false;
  }
  manifest = parsed;
  ota.error = false;
  if (version_is_newer(parsed.version, kFwVersion)) {
    ota.available = true;
    snprintf(ota.version, sizeof(ota.version), "%s", parsed.version);
    snprintf(ota.status, sizeof(ota.status), "Доступна %s", parsed.version);
    LOGI("ota: update available %s -> %s", kFwVersion, parsed.version);
  } else {
    ota.available = false;
    snprintf(ota.version, sizeof(ota.version), "%s", parsed.version);
    snprintf(ota.status, sizeof(ota.status), "Последняя версия");
    LOGI("ota: already up to date (%s)", kFwVersion);
  }
  return true;
}

bool ota_install(const Settings& settings, const ManifestInfo& manifest,
                 OtaInfo& ota, bool* flash_busy) {
  if (flash_busy != nullptr) *flash_busy = false;
  if (!manifest.bin_url[0] || !manifest.sha256[0]) {
    snprintf(ota.status, sizeof(ota.status), "В манифесте нет bin/sha256");
    return false;
  }
  if (!String(manifest.bin_url).startsWith("https://")) {
    ota.error = true;
    snprintf(ota.status, sizeof(ota.status), "bin_url должен быть https");
    return false;
  }
  ota.error = false;
  ota.progress = 0;

  // The GitHub OTA and the web /update upload share one Update singleton and
  // flash bus: refuse a second writer instead of interleaving images.
  FlashGuard flash;
  if (!flash.locked()) {
    if (flash_busy != nullptr) *flash_busy = true;
    snprintf(ota.status, sizeof(ota.status), "Идёт запись flash");
    LOGW("ota: flash busy, install deferred");
    return false;
  }

  char safe_url[256] = {};
  redact_url_for_display(manifest.bin_url, safe_url, sizeof(safe_url));
  LOGI("ota: downloading %s", safe_url);
  ota.downloading = true;
  ota.progress = 0;
  snprintf(ota.status, sizeof(ota.status), "Загрузка %s", manifest.version);
  publish_ota(ota);

  if (!render_pause()) {
    snprintf(ota.status, sizeof(ota.status), "Рендер не остановился");
    ota.downloading = false;
    publish_ota(ota);
    apply_current_backlight();
    return false;
  }
  auto restore_ui = [&]() {
    backlight_release_hold();
    render_resume();
    apply_current_backlight();
  };

  if (!backlight_force_off()) {
    snprintf(ota.status, sizeof(ota.status), "Подсветка не выключилась");
    ota.downloading = false;
    publish_ota(ota);
    restore_ui();
    return false;
  }

  WiFiClientSecure client;
  client.setHandshakeTimeout(8);
  client.useBuiltinCACertBundle();
  HTTPClient http;
  http.setConnectTimeout(8000);
  http.setTimeout(15000);
  // OTA must not follow redirects: a redirect could downgrade https->http or
  // point the verifier at a different origin than the manifest.
  http.setFollowRedirects(HTTPC_DISABLE_FOLLOW_REDIRECTS);
  http.setReuse(false);
  http.setUserAgent(String("tablo/") + kFwVersion);
  if (!http.begin(client, manifest.bin_url)) {
    snprintf(ota.status, sizeof(ota.status), "HTTP begin failed");
    restore_ui();
    ota.downloading = false;
    return false;
  }
  const int status = http.GET();
  if (status != 200) {
    snprintf(ota.status, sizeof(ota.status), "HTTP %d", status);
    http.end();
    client.stop();
    restore_ui();
    ota.downloading = false;
    return false;
  }

  const int total = http.getSize();
  if (manifest.size > 0 && total > 0 &&
      static_cast<uint32_t>(total) != manifest.size) {
    snprintf(ota.status, sizeof(ota.status), "Размер не совпадает");
    http.end();
    client.stop();
    restore_ui();
    ota.downloading = false;
    return false;
  }
  if (!Update.begin(total > 0 ? total : UPDATE_SIZE_UNKNOWN)) {
    snprintf(ota.status, sizeof(ota.status), "Нет места в OTA-слоте");
    Update.printError(Serial);
    http.end();
    client.stop();
    restore_ui();
    ota.downloading = false;
    return false;
  }

  mbedtls_sha256_context sha;
  mbedtls_sha256_init(&sha);
  mbedtls_sha256_starts(&sha, 0);

  uint8_t buf[2048];
  size_t written = 0;
  bool ok = true;
  uint32_t last_data = millis();
  Stream* stream = http.getStreamPtr();
  while (stream && (http.connected() || stream->available())) {
    watchdog_kick(WatchdogTask::NetPoll);
    const int n = stream->readBytes(buf, sizeof(buf));
    if (n <= 0) {
      if (!http.connected()) break;
      if (millis() - last_data > 20000) {
        ok = false;
        snprintf(ota.status, sizeof(ota.status), "Таймаут загрузки");
        break;
      }
      delay(5);
      continue;
    }
    last_data = millis();
    if (Update.write(buf, n) != static_cast<size_t>(n)) {
      ok = false;
      snprintf(ota.status, sizeof(ota.status), "Ошибка записи flash");
      break;
    }
    // Hash only bytes that were actually committed to the OTA partition.
    mbedtls_sha256_update(&sha, buf, n);
    written += n;
    if (total > 0 && written > static_cast<size_t>(total)) {
      ok = false;
      snprintf(ota.status, sizeof(ota.status), "Ответ больше OTA-слота");
      break;
    }
    if (total > 0) {
      ota.progress = static_cast<int>((written * 100ULL) / static_cast<uint64_t>(total));
      if ((ota.progress % 10) == 0) publish_ota(ota);
    }
  }

  unsigned char digest[32] = {};
  mbedtls_sha256_finish(&sha, digest);
  mbedtls_sha256_free(&sha);
  char actual[65];
  sha_to_hex(digest, actual);
  http.end();
  client.stop();

  if (ok && total > 0 && written != static_cast<size_t>(total)) {
    ok = false;
    snprintf(ota.status, sizeof(ota.status), "Неполная загрузка");
  }
  if (ok && manifest.size > 0 && written != manifest.size) {
    ok = false;
    snprintf(ota.status, sizeof(ota.status), "Размер не совпадает");
  }
  if (!ok || !equal_hex(actual, manifest.sha256)) {
    if (ok) {
      snprintf(ota.status, sizeof(ota.status), "SHA-256 не совпал");
      LOGE("ota: sha mismatch expected=%s actual=%s", manifest.sha256, actual);
    }
    Update.abort();
    restore_ui();
    ota.downloading = false;
    ota.progress = 0;
    return false;
  }

  if (Update.hasError() || !Update.end(true)) {
    snprintf(ota.status, sizeof(ota.status), "Update.end failed");
    Update.printError(Serial);
    Update.abort();
    restore_ui();
    ota.downloading = false;
    return false;
  }

  LOGI("ota: installed %s (%u bytes), rebooting", manifest.version,
       static_cast<unsigned>(written));
  ota.downloading = false;
  ota.progress = 100;
  snprintf(ota.status, sizeof(ota.status), "Установлено");
  publish_ota(ota);
  // The image is committed and will boot PENDING_VERIFY. Start the new image
  // with a fresh boot-guard budget so a valid rescue update can leave rescue;
  // if the new image crashes repeatedly, the normal 3-failure rule re-enters it.
  boot_guard_clear();
  delay(500);
  ESP.restart();
  return true;
}

}  // namespace tablo
