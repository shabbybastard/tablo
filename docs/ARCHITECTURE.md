# Архитектура tablo

## Слои

```text
┌──────────────────────────────────────────────┐
│ src/ui — LVGL 9.3, только C++/LVGL           │
│   ui.cpp, dashboard, settings, schedule,     │
│   brightness, modal, theme, fonts            │
└───────────────┬──────────────────────────────┘
                │ AppState (snapshot), IPlatform
┌───────────────▼──────────────────────────────┐
│ src/core — без Arduino/ESP-IDF               │
│   AppState, Settings, StateStore, IPlatform  │
│   JsonDoc/jsmn, parsers, Docker/Transmission │
│   /OpenCode parsers, upload_tracker, net_auth│
└───────────────┬──────────────────────────────┘
        ┌───────┴────────┐
        │                │
┌───────▼─────────┐  ┌───▼────────────────────┐
│ hal_esp32       │  │ hal_wasm                │
│ display/touch   │  │ SDL2 canvas             │
│ WiFi/web/OTA    │  │ mock_data.json          │
│ HTTP clients    │  │ platform_wasm           │
│ NVS/rescue      │  │                         │
└─────────────────┘  └─────────────────────────┘
```

UI не знает, какая платформа под ним. Действия (яркость, night mode,
проверка/установка OTA, reboot) идут через `IPlatform`; данные — через
`StateStore` и `AppState`.

## Потоки ESP32

| Задача | Ядро | Приоритет | Стек | Что делает |
|---|---:|---:|---:|---|
| render (`lvgl`) | 1 | 2 | 16 КБ | `lv_timer_handler`, тач 10 мс, обновление LVGL 24 мс, `ui_update` раз в 200 мс только для активного экрана |
| net (responsive) | 0 | 2 | 12 КБ | web-сервер/captive portal, Wi-Fi reconnect, NTP/часы/режим/подсветка, асинхронный скан Wi-Fi |
| net_io (blocking) | 0 | 1 | 32 КБ | HTTP/TLS, погода, miIO, Docker, Transmission, OpenCode, OTA, ping |
| loop (Arduino) | 1 | 1 | 16 КБ | boot guard, debounced NVS, microSD hot-plug, setup flow, отложенные UI-сохранения и reboot |

Правила:

- LVGL трогает только render-задача.
- Web-сервер, captive portal, Wi-Fi, часы и подсветка живут в отзывчивой
  задаче `net`; блокирующие HTTP/TLS-запросы — только в `net_io`. Поэтому
  `/config`, `/logs` и часы не замирают на время медленного опроса.
  TLS-сессии последовательные, используется встроенный CA bundle.
- Клиенты внешних сервисов (`miio_client`, `docker_client`,
  `transmission_client`, `opencode_client`) принадлежат `net_io`.
  Состояние между задачами передаётся через атомарные флаги/снимки
  `StateStore` и общие HAL-очереди (`platform_process_deferred`).
- Периодический `ui_update` обновляет только активный экран; скрытые экраны
  синхронизируются при `load_screen()`. Это убирает лишние invalidate/flush и
  мерцание RGB-панели.
- Крупные full-width полосы одного кадра собираются в один cache write-back
  перед `lv_display_flush_ready`; мелкие локальные обновления пишутся по
  областям, чтобы не раздувать диапазон.
- Запись flash сериализована `FlashGuard` (неблокирующий try-lock): и
  web-upload, и GitHub OTA берут один и тот же lock, затем
  `render_pause()` (mutex + depth + ack) и `backlight_force_off()` (LEDC 0 с
  readback, при расхождении — detach и GPIO LOW). При ошибке вызываются
  `render_resume()` и `backlight_release_hold()`, успешный OTA перезагружает
  плату. Отложенные записи NVS пропускают шаг, пока `flash_busy()`.
- `StateStore` защищён `std::mutex`; UI читает snapshot, сеть пишет целый
  `AppState`. Результат сетевого опроса отбрасывается, если generation
  настроек изменился за время запроса; повтор назначается через 5 с.

## Эмуляция и тесты

- `src/hal_wasm/` — интерактивное WASM-превью 480×480 с тачем для браузера;
  ручная проверка через `make preview`, не автоматический тест.
- `tests/ui/` — headless native LVGL smoke test (`make test-ui`): те же
  `src/ui`/`src/core`, `preview/mock_data.json`, framebuffer в памяти,
  последовательный обход всех главных экранов, настроек, яркости, расписания,
  экранов внешних сервисов, setup, OTA/SD-модалок и тем оформления.
- `make check` — быстрые проверки `scripts/check_ui_portability.sh`,
  `scripts/check_no_secrets.sh` и `scripts/check_web_patch.sh`.
- `scripts/test_qemu.sh` (`make test-fw`) — реальный `firmware.bin` в
  Espressif QEMU. QEMU не моделирует Wi-Fi, lwIP, GT911 и microSD, поэтому прошивка
  определяет его по сигнатуре в APB_CTRL, не входит в блокирующий captive
  portal, пропускает I2C-тач и не поднимает web-сервер. На реальной плате
  эти ветки не выполняются.
- `scripts/test_ota_rollback.sh` (`make test-ota`) — проверка отката OTA при
  падении образа в `PENDING_VERIFY`.
- Если PSRAM недоступна (QEMU без octal-модели), `display_begin()` логирует
  предупреждение и отключает UI вместо `ESP_ERROR_CHECK`/ребута.

## Первый запуск и microSD

`settings_need_setup()` (core) проверяет Wi-Fi SSID и admin-пароль. Если
настройки неполные, прошивка поднимает LVGL/тач и показывает setup-экран
раньше captive portal:

```
setup screen
  ├─ Wi-Fi -> SoftAP portal (как раньше) -> save NVS -> reboot
  └─ microSD -> tablo-config.json -> validate -> save NVS -> reboot
             └─ нет файла -> tablo-config.example.json (один раз)
```

- Парсер и шаблон живут в `core/settings_json` и не зависят от Arduino.
- `hal_esp32/sd_card` — SPI-монтирование, чтение/запись, hot-plug-опрос.
- `hal_esp32/sd_config` — поиск и проверка `tablo-config.json`.
- `hal_esp32/setup_flow` — блокирующий мастер первого запуска. Он подтверждает
  `PENDING_VERIFY`-образ и отложенную миграцию NVS после 10 с стабильности
  (или перед сохранением, если миграция ещё отложена) с повтором, поэтому
  мастер не может остаться без возможности сохранить настройки.
- После настройки `sd_config` продолжает опрашивать слот в main loop. Новый
  валидный конфиг показывает подтверждение на экране; хэш применённого файла
  хранится в NVS, чтобы не спрашивать повторно.
- Все SD-операции выполняются в main loop (Core 1), не в render/net-задачах.
- В QEMU и rescue mode microSD не используется.

## Данные

`AppState` — POD-ish структура фиксированного размера: время, погода/AQI
(включая влажность и ветер), данные очистителя Xiaomi, Docker (включая список
доступных контейнеров и выбор для дашборда), Transmission и OpenCode, пинги,
OTA, Wi-Fi/IP, яркость, режим экрана (`Day/Evening/Night`),
расписание, ротация главных экранов, версия, заметка, uptime, revision.
Никаких `std::string` в горячем обмене.

`NetWorker` планирует запросы: NTP и часы ведёт отзывчивая задача `net`, а
блокирующие опросы — `net_io` по интервалам:

- NTP — в `net` при подключении Wi-Fi/смене TZ;
- погода/AQI — 15 мин;
- очиститель Xiaomi (miIO) — по настройке, по умолчанию 5 мин, при ошибке
  backoff 30 с…10 мин;
- Docker Engine API — по настройке, по умолчанию 60 с; список контейнеров,
  `/info` и best-effort `/stats` по видимым контейнерам (до 6); CPU ограничен
  `100% × число ядер` из `/info`, RAM — ≤100%;
- Transmission RPC — по настройке, по умолчанию 15 с; `session-stats` +
  `torrent-get`;
- OpenCode status proxy — по настройке, по умолчанию 60 с;
- ICMP — 30 с;
- OTA manifest — при старте (через 15 с), раз в 6 ч и по кнопке; при занятом
  flash установка возвращается в очередь с повтором через 2 с.

Если generation настроек изменился во время запроса, результат отбрасывается,
а следующий опрос назначается через 5 с. Задача `net` раз в секунду
пересчитывает режим экрана по локальному времени. День/вечер/ночь задаются в
`NightSchedule`; вечер и ночь применяют отдельную палитру и собственные
уровни яркости по шкале 0–100 (по умолчанию 48% и 20%). Нулевая яркость
полностью выключает подсветку; 1–100% отображаются в аппаратные 14–100%.
Вернуть экран после 0% можно через веб-страницу `/config`.
WASM-провайдер читает `mock_data.json`, двигает часы, эмулирует OTA и режим
свежести данных превью.
miIO-клиент (`hal_esp32/miio_client`) работает только в `net_io`: UDP 54321,
рукопожатие, AES-128-CBC/MD5, затем `get_properties` (MIoT) или `get_prop`
(старые 2/2S/Pro). Токен хранится в NVS и никогда не попадает в `AppState`.

Парсеры внешних HTTP-сервисов (`core/docker`, `core/transmission`,
`core/opencode`) не зависят от Arduino. HAL-клиенты
(`hal_esp32/docker_client`, `transmission_client`, `opencode_client`,
`http_client`) выполняют последовательные HTTP-запросы в `net_io`, а
`net_worker` хранит таймеры, backoff и публикует свежие данные в `AppState`.

## Настройки и секреты

`NvsSettings` (namespace `tablo`) читает defaults из `include/secrets.h`
(если есть), затем перекрывает значениями NVS. Настройки пишутся одним
NVS-blob (`SettingsBlob`, версия 6; v1–v5 мигрируют) вместе с хэшем
последнего microSD-конфига; старые по-ключевые значения читаются как fallback
при первом обновлении. В v4 хранится маркер шкалы яркости: raw-duty значения
предыдущих прошивок один раз переводятся в шкалу 0–100%, после чего повторно
не пересчитываются. В v5 добавлены `note_enabled` и шестой слот
`docker_selected` (до 6 контейнеров), в v6 — `backlight_pwm_hz` и
`backlight_min_duty`.
При `PENDING_VERIFY` запись мигрированного v6-blob откладывается до
подтверждения образа (10 с self-test или пользовательское сохранение в
мастере настройки); `save_checked_status()` различает `Ok`, `Invalid`,
`Deferred`, `FlashBusy` и `WriteFailed`, поэтому отложенные Wi-Fi/reboot не
теряются при временно занятом flash. Legacy-ключи удаляются только после
успешной записи blob. Запись из UI дебаунсится через
`mark_dirty_locked()`/`tick()`, из `/config` — сразу.

Секреты никогда не коммитятся: `include/secrets.h` в `.gitignore`,
`include/secrets.example.h` — только заглушки. В mock/docs — TEST-NET адреса.

## Web/OTA

- `/config` — HTML-форма, Basic Auth, сохранение в NVS + reboot. Настройки
  сгруппированы в сворачиваемые `<details>`-спойлеры; группа «Экран и
  яркость» открыта по умолчанию, чтобы вернуть подсветку после 0%. Секции:
  устройство/яркость, расписание, Wi-Fi и доступ, погода, очиститель, Docker,
  Transmission, OpenCode, ICMP, OTA. OpenCode опрашивает компактный JSON
  локального прокси, а не полный ответ статус-страницы. POST защищён
  CSRF-токеном и проверкой Origin/Host; лимит тела — 16 КБ (через форк
  `lib/WebServer`), ответы с security-заголовками.
- `/update` — multipart `.bin`, Basic Auth, CSRF/Origin, `UploadTracker`
  проверяет фактический размер файла и лимит OTA-слота (`0x5F0000`), таймаут
  120 с и минимальную скорость; порядок `FlashGuard` → `render_pause()` →
  `backlight_force_off()` → `Update.begin()`; на ошибке ресурсы возвращаются.
- `/logs` — ring buffer 100×160 байт, построчная chunks-выдача, Basic Auth.
- OTA GitHub Pages: manifest → semver compare → HTTPS bin без редиректов →
  SHA-256 и размер → `Update.end(true)`; при несовпадении `Update.abort()`.
  Образ остаётся `PENDING_VERIFY` до 10 с стабильной работы; подтверждение
  образа и отложенной миграции NVS выполняется в `ota_confirm_pending()`.

## Rescue

`RTC_NOINIT_ATTR` хранит magic + число неудачных стартов. После трёх стартов
без 10 секунд стабильности:

- нет LVGL/API-воркеров;
- recovery-web на `:81` (`/update`, `/logs`) поднимается до дисплея и не
  блокируется captive portal на `:80`; если нужен AP, его SSID/пароль
  показываются на экране или в UART при отказе дисплея; при незаданном
  пароле администратора используется одноразовый пароль `rescue`, который
  показывается на экране и в UART;
- успешный OTA сбрасывает счётчик и даёт новой прошивке свежие 3 попытки;
  дополнительно счётчик очищается после 10 с стабильной работы (и теряется
  при полном обесточивании RTC-памяти).

## Память

- RGB framebuffer: 480×480×2 ≈ 460 КБ в PSRAM;
- bounce buffer: два по 480×16×2 ≈ 15 КБ, всего ≈ 30 КБ во внутренней DRAM;
- LVGL heap: 512 КБ, выделяется из PSRAM;
- LVGL draw buffer: 480×24×2 ≈ 23 КБ internal DMA;
- кэш теней LVGL: 64×64 ≈ 4 КБ;
- `net_io` stack 32 КБ (TLS/mbedTLS verification), `net` 12 КБ, render 16 КБ
  (выросший AppState + LVGL), Arduino loop 16 КБ.

При OOM сначала уменьшать `LV_MEM_SIZE`/draw buffer, не отключать bounce.

Плавность: RGB-панель при проверенных 12 МГц PCLK обновляется примерно на
42.3 Гц (23.66 мс/кадр), поэтому LVGL refresh выставлен в 24 мс, а render-задача
просыпается каждые 2 мс, чтобы таймер не квантовался в 25 мс. Тач опрашивается
каждые 10 мс. Более высокий PCLK, увеличенный draw buffer или bounce buffer
требуют проверки на конкретной панели: при нехватке internal RAM или полосы
PSRAM возможны underrun и артефакты.
