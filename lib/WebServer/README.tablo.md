# WebServer fork (tablo)

Исходники скопированы из Arduino ESP32 core 3.3.13
(`framework-arduinoespressif32/libraries/WebServer`) и изменены локально:

- `WebServer.h`: добавлены `setRequestBodyLimit()` / `bodyLimitForUri()` и
  поля для per-path лимитов тела.
- `Parsing.cpp`: до разбора/буферизации тела проверяется `Content-Length`;
  для `/update` разрешён размер OTA-слота, для остальных POST — 16 КБ.

Патч нужен, потому что upstream `WebServer` читает тело POST до вызова
route-handler и не позволяет ограничить его из приложения.

При обновлении Arduino core нужно перенести эти изменения в новую версию
`WebServer` (файлы `WebServer.h` и `Parsing.cpp`).
