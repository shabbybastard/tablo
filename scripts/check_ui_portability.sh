#!/usr/bin/env bash
set -euo pipefail
ROOT="$(cd "$(dirname "$0")/.." && pwd)"
cd "$ROOT"

fail() {
  echo "UI/core portability check failed: $*" >&2
  exit 1
}

check_no_matches() {
  local pattern="$1"
  local message="$2"
  local matches rc
  set +e
  matches="$(grep -RInE "$pattern" src/ui src/core)"
  rc=$?
  set -e
  if [[ $rc -eq 0 ]]; then
    echo "$matches" >&2
    fail "$message"
  fi
  [[ $rc -eq 1 ]] || fail "grep error while checking $message"
}

check_no_matches '#include[[:space:]]*[<"](Arduino|WiFi|ESPmDNS|Preferences|WebServer|Update|LittleFS|NetworkClient|NetworkServer|HTTPClient|FS|SPI|Wire|SD|sdkconfig\.h|lwip/|esp_[^"]*|driver/|freertos/)' 'Arduino/ESP-IDF/LittleFS/lwIP include found'
check_no_matches '\b(esp_|xTaskCreate|vTaskDelay|xQueueCreate|nvs_open|gpio_[a-z]|millis\(|delay\(|Serial\.|pinMode\(|digitalWrite\(|analogRead\(|ledc)' 'platform call found'

echo "UI/core portability check: OK"
