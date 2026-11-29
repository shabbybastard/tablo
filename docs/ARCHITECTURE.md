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
│   AppState, Settings, StateStore, IDataProv. │
│   JsonDoc/jsmn, parsers, Docker/Transmission │
│   /OpenCode parsers, version compare       │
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

| Задача | Ядро | Приоритет | Что делает |
|---|---:|---:|---|
| render (`lvgl`) | 1 | 2 | `lv_timer_handler`, тач 10 мс, обновление LVGL 24 мс, `ui_update` раз в 200 мс только для активного экрана |
| net | 0 | 1 | web-сервер, Wi-Fi, NTP, HTTP(S), OTA, ping, режим экрана |
| loop (Arduino) | 1 | 1 | boot guard, debounced NVS, microSD hot-plug |

Правила:

- LVGL трогает только render-задача.
- Сеть и web — только net-задача; TLS-сессии последовательные.
- Периодический `ui_update` обновляет только активный экран; скрытые экраны
  синхронизируются при `load_screen()`. Это убирает лишние invalidate/flush и
  мерцание RGB-панели.
- Крупные full-width полосы одного кадра собираются в один cache write-back
  перед `lv_display_flush_ready`; мелкие локальные обновления пишутся по
  областям, чтобы не раздувать диапазон.
- На время записи flash: `render_pause()` + `backlight_set(0)`, после ошибки
  `render_resume()` + восстановление яркости. Успешный OTA перезагружает плату.
- `StateStore` защищён `std::mutex`; UI читает snapshot, сеть пишет целый
  `AppState`.

## Эмуляция и тесты

- `src/hal_wasm/` — интерактивное WASM-превью 480×480 с тачем для браузера;
  ручная проверка через `make preview`, не автоматический тест.
- `tests/ui/` — headless native LVGL smoke test (`make test-ui`): те же
  `src/ui`/`src/core`, `preview/mock_data.json`, framebuffer в памяти,
  последовательный обход двух dashboard-экранов, настроек, яркости,
  расписания, внешних сервисов, setup и OTA/SD-модалок.
- `scripts/test_qemu.sh` (`make test-fw`) — реальный `firmware.bin` в
  Espressif QEMU. QEMU не моделирует Wi-Fi, lwIP, GT911 и microSD, поэтому прошивка
  определяет его по сигнатуре в APB_CTRL, не входит в блокирующий captive
  portal, пропускает I2C-тач и не поднимает web-сервер. На реальной плате
  эти ветки не выполняются.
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
- `hal_esp32/setup_flow` — блокирующий мастер первого запуска.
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

`IDataProvider` — блокирующий интерфейс, вызывается только из net-задачи.
Реализация на ESP32 планирует запросы по интервалам:

- NTP — при подключении Wi-Fi;
- погода/AQI — 15 мин;
- очиститель Xiaomi (miIO) — по настройке, по умолчанию 5 мин, при ошибке
  backoff 30 с…5 мин;
- Docker Engine API — по настройке, по умолчанию 60 с; список контейнеров,
  `/info` и best-effort `/stats`;
- Transmission RPC — по настройке, по умолчанию 15 с; `session-stats` +
  `torrent-get`;
- OpenCode status proxy — по настройке, по умолчанию 60 с;
- ICMP — 30 с;
- OTA manifest — при старте (через 15 с), раз в 6 ч и по кнопке.

Net-задача также раз в секунду пересчитывает режим экрана по локальному
времени. День/вечер/ночь задаются в `NightSchedule`; вечер и ночь
применяют отдельную палитру и собственные уровни яркости по шкале 0–100
(по умолчанию 48% и 20%). Нулевая яркость полностью выключает подсветку;
1–100% отображаются в аппаратные 14–100%. Вернуть экран после 0% можно через
веб-страницу `/config`.
WASM-провайдер читает `mock_data.json`, двигает часы и эмулирует OTA.
miIO-клиент (`hal_esp32/miio_client`) работает только в net-задаче: UDP 54321,
рукопожатие, AES-128-CBC/MD5, затем `get_properties` (MIoT) или `get_prop`
(старые 2/2S/Pro). Токен хранится в NVS и никогда не попадает в `AppState`.

Парсеры внешних HTTP-сервисов (`core/docker`, `core/transmission`,
`core/opencode`) не зависят от Arduino. HAL-клиенты
(`hal_esp32/docker_client`, `transmission_client`, `opencode_client`)
выполняют последовательные HTTP-запросы в net-задаче, а `net_worker` хранит
таймеры, backoff и публикует свежие данные в `AppState`.

## Настройки и секреты

`NvsSettings` (namespace `tablo`) читает defaults из `include/secrets.h`
(если есть), затем перекрывает значениями NVS. Настройки пишутся одним
NVS-blob (`SettingsBlob`, версия 4; v1–v3 мигрируют) вместе с хэшем
последнего microSD-конфига; старые по-ключевые значения читаются как fallback
при первом обновлении. В v4 хранится маркер шкалы яркости: raw-duty значения
предыдущих прошивок один раз переводятся в шкалу 0–100%, после чего повторно
не пересчитываются. Запись из UI дебаунсится
(`set_brightness`/`set_night_mode`/`set_schedule`/`set_schedule_brightness`/
`set_rotation` + `tick()`),
из `/config` — сразу.

Секреты никогда не коммитятся: `include/secrets.h` в `.gitignore`,
`include/secrets.example.h` — только заглушки. В mock/docs — TEST-NET адреса.

## Web/OTA

- `/config` — HTML-форма, Basic Auth, сохранение в NVS + reboot. Настройки
  сгруппированы в сворачиваемые `<details>`-спойлеры; группа «Экран и
  яркость» открыта по умолчанию, чтобы вернуть подсветку после 0%. Секции:
  устройство/яркость, расписание, Wi-Fi и доступ, погода, очиститель, Docker,
  Transmission, OpenCode, ICMP, OTA. OpenCode опрашивает компактный JSON
  локального прокси, а не полный ответ статус-страницы.
- `/update` — multipart `.bin`, Basic Auth, пауза рендера, `Update.end(true)`.
- `/logs` — ring buffer 100×160 байт, Basic Auth.
- OTA GitHub Pages: manifest → semver compare → HTTPS bin → SHA-256 →
  `Update.end(true)`; при несовпадении `Update.abort()`.

## Rescue

`RTC_NOINIT_ATTR` хранит magic + число неудачных стартов. После трёх стартов
без 10 секунд стабильности:

- нет LVGL/API-воркеров;
- recovery-web на `:81` (`/update`, `/logs`) поднимается до дисплея и не
  блокируется captive portal на `:80`; если нужен AP, его SSID/пароль
  показываются на экране или в UART при отказе дисплея;
- счётчик очищается только успешным OTA или power-cycle RTC-памяти.

## Память

- RGB framebuffer: 480×480×2 ≈ 460 КБ в PSRAM;
- bounce buffer: два по 480×16×2 ≈ 15 КБ, всего ≈ 30 КБ во внутренней DRAM;
- LVGL heap: 256 КБ, выделяется из PSRAM;
- LVGL draw buffer: 480×24×2 ≈ 23 КБ internal DMA;
- кэш теней LVGL: 64×64 ≈ 4 КБ;
- net task stack 32 КБ (TLS/mbedTLS verification), render 16 КБ
  (выросший AppState + LVGL), Arduino loop 16 КБ.

При OOM сначала уменьшать `LV_MEM_SIZE`/draw buffer, не отключать bounce.

Плавность: RGB-панель при проверенных 12 МГц PCLK обновляется примерно на
42.3 Гц (23.66 мс/кадр), поэтому LVGL refresh выставлен в 24 мс, а render-задача
просыпается каждые 2 мс, чтобы таймер не квантовался в 25 мс. Тач опрашивается
каждые 10 мс. Более высокий PCLK, увеличенный draw buffer или bounce buffer
требуют проверки на конкретной панели: при нехватке internal RAM или полосы
PSRAM возможны underrun и артефакты.
