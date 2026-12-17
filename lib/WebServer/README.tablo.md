# WebServer fork (tablo)

Исходники скопированы из Arduino ESP32 core 3.3.13
(`framework-arduinoespressif32/libraries/WebServer`) и изменены локально:

- `WebServer.h`: добавлены `setRequestBodyLimit()` /
  `setRequestBodyLimit(path, limit)` / `bodyLimitForUri()`, `clientContentLength()`
  и поля для per-path лимитов тела; для потоковых ответов есть
  `chunkResponseBegin()` / `chunkWrite()` / `chunkResponseEnd()`.
- `Parsing.cpp`: до разбора/буферизации тела проверяется `Content-Length`;
  запросы без длины и `Transfer-Encoding: chunked` отклоняются (`411`), при
  превышении лимита возвращается `413` без чтения тела. Приложение задаёт
  16 КБ для `/config` и captive portal, а для `/update` — размер OTA-слота
  плюс запас на multipart-обёртку.

Патч нужен, потому что upstream `WebServer` читает тело POST до вызова
route-handler и не позволяет ограничить его из приложения.
`scripts/check_web_patch.sh` (входит в `make check`) проверяет наличие
`setRequestBodyLimit` в `WebServer.h`/`Parsing.cpp`; остальные изменения
форка при обновлении core нужно сверять вручную.

При обновлении Arduino core нужно перенести изменения в новую версию
`WebServer` — файлы `WebServer.h`, `Parsing.cpp` и `WebServer.cpp`
(реализации `chunkResponseBegin()`/`chunkWrite()`/`chunkResponseEnd()` и
`clientContentLength()` находятся в `WebServer.cpp`).
