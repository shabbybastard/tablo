#undef NDEBUG
#include <cassert>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <limits>
#include <string>

#include "core/date_format.h"
#include "core/docker.h"
#include "core/json.h"
#include "core/miio.h"
#include "core/net_auth_core.h"
#include "core/opencode_status.h"
#include "core/parsers.h"
#include "core/settings.h"
#include "core/schedule.h"
#include "core/settings_json.h"
#include "core/settings_validate.h"
#include "core/state_store.h"
#include "core/transmission.h"
#include "core/upload_tracker.h"
#include "hal_esp32/flash_guard.h"

namespace {

using tablo::AppState;
using tablo::JsonDoc;
using tablo::ManifestInfo;
using tablo::Settings;
using tablo::WeatherInfo;
using tablo::g_state;

template <size_t N>
void assert_terminated(const char (&text)[N]) {
  assert(std::memchr(text, '\0', N) != nullptr);
}

void test_upload_tracker() {
  using tablo::UploadTracker;
  UploadTracker tracker;
  assert(!tracker.ready());

  // Multipart body is larger than the file: the request Content-Length is
  // only a sanity bound, while HTTPUpload::totalSize is the file size.
  assert(!tracker.begin(0, 1000));
  assert(tracker.begin(1250, 1000));
  assert(tracker.add_chunk(400, 1000));
  assert(tracker.add_chunk(300, 1000));
  assert(tracker.received_bytes() == 700);
  assert(!tracker.ready());
  assert(!tracker.finish(701, 1000));
  assert(tracker.finish(700, 1000));
  assert(tracker.ready());
  assert(tracker.expected_bytes() == 700);

  // Multipart overhead is bounded and file size is enforced.
  UploadTracker too_big_body;
  assert(!too_big_body.begin(1000 + UploadTracker::kMultipartOverheadBytes + 1,
                             1000));
  UploadTracker too_big_file;
  assert(too_big_file.begin(1200, 1000));
  assert(too_big_file.add_chunk(900, 1000));
  assert(!too_big_file.add_chunk(101, 1000));
  assert(!too_big_file.finish(1001, 1000));
  UploadTracker empty_file;
  assert(empty_file.begin(300, 1000));
  assert(!empty_file.finish(0, 1000));
  assert(!empty_file.ready());
  assert(!empty_file.finish(1, 1000));

  UploadTracker exact;
  assert(exact.begin(1000 + UploadTracker::kMultipartOverheadBytes, 1000));
  assert(exact.add_chunk(1000, 1000));
  assert(!exact.add_chunk(1, 1000));
  assert(exact.finish(1000, 1000));
  assert(!exact.add_chunk(0, 1000));
  exact.reset();
  assert(!exact.ready());
  assert(exact.begin(100, 1000));
  assert(!exact.finish(1, 1000));
}

void test_flash_guard() {
  assert(!tablo::flash_busy());
  {
    tablo::FlashGuard guard;
    assert(guard.locked());
    assert(tablo::flash_busy());
    tablo::FlashGuard second;
    assert(!second.locked());
  }
  assert(!tablo::flash_busy());
  assert(tablo::flash_try_lock());
  assert(tablo::flash_busy());
  tablo::flash_unlock();
  assert(!tablo::flash_busy());
}

void test_net_auth_core() {
  using namespace tablo::net_auth_core;

  const char* csrf = "0123456789abcdef0123456789abcdef";
  assert(constant_time_equals(csrf, 32, csrf, 32));
  assert(!constant_time_equals(csrf, 32, "0123456789abcdef0123456789abcdee", 32));
  assert(!constant_time_equals(csrf, 32, csrf, 31));
  assert(!constant_time_equals(nullptr, 0, csrf, 0));

  assert(normalize_host_token("  [Fe80::1%25eth0]:80  ") == "[fe80::1");
  assert(normalize_host_token("[FE80::1%25eth0]") == "fe80::1");
  assert(normalize_host_token("Tablo.Local.") == "tablo.local");
  std::string host;
  assert(parse_authority_host("192.0.2.1:80", host) && host == "192.0.2.1");
  assert(parse_authority_host("TABLO.LOCAL:1234", host) &&
         host == "tablo.local");
  assert(parse_authority_host("[fe80::1%25eth0]:80", host) &&
         host == "fe80::1");
  assert(parse_authority_host("[2001:db8::1]", host) &&
         host == "2001:db8::1");
  assert(!parse_authority_host("2001:db8::1", host));
  assert(!parse_authority_host("host:", host));
  assert(!parse_authority_host(":80", host));
  assert(!parse_authority_host("host:abc", host));
  assert(!parse_authority_host("[fe80::1", host));
  assert(!parse_authority_host("", host));

  assert(origin_host("https://Tablo.Local:443/path?x=1") == "tablo.local");
  assert(origin_host("http://[fe80::1%25eth0]:81/x") == "fe80::1");
  assert(origin_host("null").empty());
  assert(origin_host("not-an-origin").empty());
  assert(origin_host("://host").empty());
}

void test_json_paths() {
  const char* json = R"json({
    "name": "tablo",
    "count": 42,
    "limit": 4294967295,
    "ratio": 2.6,
    "enabled": true,
    "weather": { "temp_c": -3, "condition": "Облачно" },
    "items": [
      { "name": "a", "value": 1, "ok": true },
      { "name": "b", "value": 2, "ok": false }
    ],
    "nums": [10, 20, 30],
    "tags": ["one", "two"],
    "escaped": "quote \" backslash \\ slash \/ tab\t unicode \u00e9 smile \uD83D\uDE00"
  })json";

  JsonDoc doc;
  assert(doc.parse(json, std::strlen(json)));

  char text[64];
  assert(doc.get_string("name", text, sizeof(text)));
  assert(std::strcmp(text, "tablo") == 0);

  long number = 0;
  assert(doc.get_int("count", number));
  assert(number == 42);
  assert(doc.get_int("ratio", number));
  assert(number == 3);
  assert(doc.get_int("weather.temp_c", number));
  assert(number == -3);
  assert(doc.get_int_exact("count", number));
  assert(number == 42);
  assert(!doc.get_int_exact("ratio", number));
  assert(doc.get_int_exact("weather.temp_c", number));
  assert(number == -3);
  assert(!doc.get_int_exact("enabled", number));

  uint32_t limit = 0;
  assert(doc.get_uint("limit", limit));
  assert(limit == UINT32_MAX);
  assert(!doc.get_uint("weather.temp_c", limit));

  bool flag = false;
  assert(doc.get_bool("enabled", flag));
  assert(flag);
  assert(!doc.get_bool("count", flag));

  assert(doc.get_string("weather.condition", text, sizeof(text)));
  assert(std::strcmp(text, "Облачно") == 0);

  assert(doc.array_size("items") == 2);
  assert(doc.array_size("nums") == 3);
  assert(doc.array_size("tags") == 2);
  assert(doc.array_size("name") == -1);
  assert(doc.array_size("missing") == -1);
  assert(doc.array_size("") == -1);

  assert(doc.get_string_at("items", 0, "name", text, sizeof(text)));
  assert(std::strcmp(text, "a") == 0);
  assert(doc.get_string_at("items", 1, "name", text, sizeof(text)));
  assert(std::strcmp(text, "b") == 0);

  assert(doc.get_int_at("items", 0, "value", number));
  assert(number == 1);
  assert(doc.get_int_at("items", 1, "value", number));
  assert(number == 2);

  assert(doc.get_bool_at("items", 0, "ok", flag));
  assert(flag);
  assert(doc.get_bool_at("items", 1, "ok", flag));
  assert(!flag);

  assert(doc.get_int_at("nums", 1, nullptr, number));
  assert(number == 20);
  assert(doc.get_int_at("nums", 2, nullptr, number));
  assert(number == 30);

  assert(doc.get_string_at("tags", 1, nullptr, text, sizeof(text)));
  assert(std::strcmp(text, "two") == 0);

  assert(!doc.get_string_at("items", 0, nullptr, text, sizeof(text)));
  assert(!doc.get_int_at("items", 0, "name", number));
  assert(!doc.get_int_at("items", 5, "value", number));
  assert(!doc.get_int_at("items", -1, "value", number));
  assert(!doc.get_int_at("items", 0, "missing", number));
  assert(!doc.get_string_at("missing", 0, nullptr, text, sizeof(text)));

  char tiny[4];
  assert(!doc.get_string("name", tiny, sizeof(tiny)));

  const char* expected_escaped =
      "quote \" backslash \\ slash / tab\t unicode \xC3\xA9 smile \xF0\x9F\x98\x80";
  assert(doc.get_string("escaped", text, sizeof(text)));
  assert(std::strcmp(text, expected_escaped) == 0);

  assert(!doc.get_string("missing", text, sizeof(text)));
  assert(!doc.get_string("weather.temp_c", text, sizeof(text)));
  assert(!doc.get_int("name", number));
  assert(!doc.get_bool("weather.temp_c", flag));
  assert(!doc.get_string("name", text, 0));

  assert(!doc.parse("{", 1));
  assert(!doc.parse("", 0));
  assert(!doc.parse(nullptr, 0));
  assert(!doc.parse("not json", 8));

  const char* root_array = R"json([1, 2, 3])json";
  JsonDoc array_doc;
  assert(array_doc.parse(root_array, std::strlen(root_array)));
  assert(array_doc.array_size("") == 3);
  assert(array_doc.get_int_at("", 2, nullptr, number));
  assert(number == 3);
}

void test_manifest() {
  const char* json =
      R"json({"version":"1.2.3","bin_url":"https://example.com/fw.bin","sha256":"0123456789abcdef0123456789abcdef0123456789abcdef0123456789abcdef","size":1234567})json";

  ManifestInfo manifest;
  assert(tablo::parse_manifest(json, std::strlen(json), manifest));
  assert(std::strcmp(manifest.version, "1.2.3") == 0);
  assert(std::strcmp(manifest.bin_url, "https://example.com/fw.bin") == 0);
  assert(std::strcmp(manifest.sha256,
                     "0123456789abcdef0123456789abcdef0123456789abcdef0123456789abcdef") ==
         0);
  assert(manifest.size == 1234567u);

  const char* no_size =
      R"json({"version":"2.0.0","bin_url":"https://example.com/fw.bin","sha256":"ABCDEF0123456789ABCDEF0123456789ABCDEF0123456789ABCDEF0123456789"})json";
  ManifestInfo no_size_manifest;
  assert(tablo::parse_manifest(no_size, std::strlen(no_size), no_size_manifest));
  assert(no_size_manifest.size == 0);

  const char* http_url =
      R"json({"version":"1.0.0","bin_url":"http://example.com/fw.bin","sha256":"0123456789abcdef0123456789abcdef0123456789abcdef0123456789abcdef"})json";
  ManifestInfo unused;
  assert(!tablo::parse_manifest(http_url, std::strlen(http_url), unused));

  const char* short_sha =
      R"json({"version":"1.0.0","bin_url":"https://example.com/fw.bin","sha256":"abc"})json";
  assert(!tablo::parse_manifest(short_sha, std::strlen(short_sha), unused));

  const char* bad_hex =
      R"json({"version":"1.0.0","bin_url":"https://example.com/fw.bin","sha256":"0123456789abcdef0123456789abcdef0123456789abcdef0123456789abcdeg"})json";
  assert(!tablo::parse_manifest(bad_hex, std::strlen(bad_hex), unused));

  const char* missing_version =
      R"json({"bin_url":"https://example.com/fw.bin","sha256":"0123456789abcdef0123456789abcdef0123456789abcdef0123456789abcdef"})json";
  assert(!tablo::parse_manifest(missing_version, std::strlen(missing_version), unused));

  const char* invalid = "{";
  assert(!tablo::parse_manifest(invalid, std::strlen(invalid), unused));

  std::string long_url = "https://example.com/" + std::string(220, 'a');
  std::string long_manifest =
      "{\"version\":\"1.0.0\",\"bin_url\":\"" + long_url +
      "\",\"sha256\":\"0123456789abcdef0123456789abcdef0123456789abcdef0123456789abcdef\"}";
  assert(!tablo::parse_manifest(long_manifest.c_str(), long_manifest.size(),
                                unused));

  std::string long_version = "{\"version\":\"" + std::string(30, '1') +
                             "\",\"bin_url\":\"https://example.com/fw.bin\","
                             "\"sha256\":\"0123456789abcdef0123456789abcdef0123456789abcdef0123456789abcdef\"}";
  assert(!tablo::parse_manifest(long_version.c_str(), long_version.size(),
                                unused));
}

void test_version_compare() {
  assert(tablo::version_is_newer("1.2.4", "1.2.3"));
  assert(tablo::version_is_newer("1.10.0", "1.9.9"));
  assert(tablo::version_is_newer("2.0", "1.9.9"));
  assert(tablo::version_is_newer("1.2.3.1", "1.2.3"));
  assert(tablo::version_is_newer("1.2.3-dev", "1.2.2"));
  assert(!tablo::version_is_newer("1.2.3", "1.2.3"));
  assert(!tablo::version_is_newer("1.2.2", "1.2.3"));
  assert(!tablo::version_is_newer("1.2.4abc", "1.2.3"));
  assert(!tablo::version_is_newer("1.2.3-dev", "1.2.3"));
  assert(!tablo::version_is_newer("1.2.3", "1.2.3-dev"));
  assert(!tablo::version_is_newer("", "1.0.0"));
  assert(!tablo::version_is_newer("1.0.0", ""));
  assert(!tablo::version_is_newer("garbage", "1.0.0"));
}

void test_weather() {
  WeatherInfo weather;
  weather.pm25 = 7;
  weather.aqi = 33;
  weather.humidity = 55;
  weather.wind_ms = 9;
  std::strcpy(weather.condition, "old");

  const char* json =
      R"json({"current":{"temperature_2m":-3.6,"apparent_temperature":-7.5,"weather_code":3}})json";
  assert(tablo::parse_openmeteo_weather(json, std::strlen(json), weather));
  assert(weather.valid);
  assert(weather.temp_c == -4);
  assert(weather.feels_like_c == -8);
  assert(std::strcmp(weather.condition, "Облачно") == 0);
  assert(weather.pm25 == 7);
  assert(weather.aqi == 33);
  assert(weather.humidity == 55);
  assert(weather.wind_ms == 9);

  const char* extras =
      R"json({"current":{"temperature_2m":10.4,"apparent_temperature":9.6,"weather_code":1,"relative_humidity_2m":63.5,"wind_speed_10m":4.6}})json";
  assert(tablo::parse_openmeteo_weather(extras, std::strlen(extras), weather));
  assert(weather.temp_c == 10);
  assert(weather.feels_like_c == 10);
  assert(weather.humidity == 64);
  assert(weather.wind_ms == 5);

  const char* clamped =
      R"json({"current":{"temperature_2m":0,"apparent_temperature":0,"weather_code":0,"relative_humidity_2m":250,"wind_speed_10m":40000}})json";
  assert(tablo::parse_openmeteo_weather(clamped, std::strlen(clamped), weather));
  assert(weather.humidity == 100);
  assert(weather.wind_ms == 32767);

  const char* dry =
      R"json({"current":{"temperature_2m":0,"apparent_temperature":0,"weather_code":0,"relative_humidity_2m":-5}})json";
  assert(tablo::parse_openmeteo_weather(dry, std::strlen(dry), weather));
  assert(weather.humidity == 0);

  const char* null_temp =
      R"json({"current":{"temperature_2m":null,"apparent_temperature":-7.5,"weather_code":3}})json";
  WeatherInfo unchanged;
  unchanged.temp_c = 5;
  assert(!tablo::parse_openmeteo_weather(null_temp, std::strlen(null_temp), unchanged));
  assert(unchanged.temp_c == 5);
  assert(!unchanged.valid);

  assert(std::strcmp(tablo::wmo_condition_ru(0), "Ясно") == 0);
  assert(std::strcmp(tablo::wmo_condition_ru(3), "Облачно") == 0);
  assert(std::strcmp(tablo::wmo_condition_ru(45), "Туман") == 0);
  assert(std::strcmp(tablo::wmo_condition_ru(61), "Дождь") == 0);
  assert(std::strcmp(tablo::wmo_condition_ru(71), "Снег") == 0);
  assert(std::strcmp(tablo::wmo_condition_ru(95), "Гроза") == 0);
  assert(std::strcmp(tablo::wmo_condition_ru(-1), "Нет данных") == 0);
}

void test_air() {
  WeatherInfo weather;
  weather.valid = true;
  weather.temp_c = -5;
  weather.feels_like_c = -8;
  std::strcpy(weather.condition, "Облачно");

  const char* json = R"json({"current":{"pm2_5":12.6,"us_aqi":48.4}})json";
  assert(tablo::parse_openmeteo_air(json, std::strlen(json), weather));
  assert(weather.valid);
  assert(weather.pm25 == 13);
  assert(weather.aqi == 48);
  assert(weather.temp_c == -5);
  assert(weather.feels_like_c == -8);
  assert(std::strcmp(weather.condition, "Облачно") == 0);

  WeatherInfo unchanged;
  unchanged.pm25 = 4;
  unchanged.aqi = 9;
  const char* bad = R"json({"current":{"pm2_5":null,"us_aqi":48}})json";
  assert(!tablo::parse_openmeteo_air(bad, std::strlen(bad), unchanged));
  assert(unchanged.pm25 == 4);
  assert(unchanged.aqi == 9);
}

void test_state_store() {
  AppState first;
  first.wifi_rssi = -40;
  first.revision = 10;
  g_state.set(first);

  AppState snapshot = g_state.snapshot();
  assert(snapshot.revision == 11);
  assert(snapshot.wifi_rssi == -40);

  g_state.update_wifi(true, -52, "192.0.2.42");
  snapshot = g_state.snapshot();
  assert(snapshot.revision == 12);
  assert(snapshot.wifi_connected);
  assert(snapshot.wifi_rssi == -52);
  assert(std::strcmp(snapshot.ip, "192.0.2.42") == 0);

  g_state.update_wifi(false, -90, nullptr);
  snapshot = g_state.snapshot();
  assert(snapshot.revision == 13);
  assert(!snapshot.wifi_connected);
  assert(snapshot.ip[0] == '\0');

  g_state.update_wifi(true, -50, "12345678901234567890");
  snapshot = g_state.snapshot();
  assert(snapshot.revision == 14);
  assert(std::strlen(snapshot.ip) == sizeof(snapshot.ip) - 1);
  assert(std::strcmp(snapshot.ip, "123456789012345") == 0);
}

void test_settings() {
  const Settings settings = tablo::default_settings();

  assert(settings.brightness == 80);
  assert(settings.evening_brightness == 48);
  assert(settings.night_brightness == 20);
  assert(settings.backlight_pwm_hz == 1000);
  assert(settings.backlight_min_duty == 14);
  assert(!settings.night_mode);
  assert(settings.auto_ota);
  assert(!settings.schedule.enabled);
  assert(tablo::night_schedule_valid(settings.schedule));
  assert(std::strcmp(settings.timezone, "MSK-3") == 0);
  assert(std::strcmp(settings.note, "Все системы в норме") == 0);

  assert_terminated(settings.wifi_ssid);
  assert_terminated(settings.wifi_password);
  assert_terminated(settings.admin_user);
  assert_terminated(settings.admin_password);
  assert_terminated(settings.timezone);
  assert_terminated(settings.weather_lat);
  assert_terminated(settings.weather_lon);
  assert_terminated(settings.ping_gw);
  assert_terminated(settings.ping_vps);
  assert_terminated(settings.ping_dns);
  assert_terminated(settings.ota_manifest_url);
  assert_terminated(settings.note);
}

void test_json_exact_lengths() {
  const char* json = R"json({"s":"hello","e":"a\u00e9b","long":"1234567890"})json";
  JsonDoc doc;
  assert(doc.parse(json, std::strlen(json)));
  assert(doc.has("s"));
  assert(doc.has("e"));
  assert(!doc.has("missing"));
  assert(doc.get_string_length("s") == 5);
  assert(doc.get_string_length("e") == 4);  // a + U+00E9 (2 bytes) + b
  assert(doc.get_string_length("long") == 10);
  assert(doc.get_string_length("missing") == -1);
  assert(doc.get_string_length("s") == static_cast<int>(std::strlen("hello")));

  char tiny[4];
  assert(!doc.get_string("long", tiny, sizeof(tiny)));
  assert(doc.get_string_length("long") == 10);

  const char* multiple = R"json({"a":1}{"b":2})json";
  JsonDoc multi_doc;
  assert(!multi_doc.parse(multiple, std::strlen(multiple)));
  const char* padded = " \n{\"a\":1}\t ";
  assert(multi_doc.parse(padded, std::strlen(padded)));

  const char* string_root = R"json("abc")json";
  JsonDoc string_doc;
  assert(string_doc.parse(string_root, std::strlen(string_root)));

  const std::string max_text = std::to_string(std::numeric_limits<long>::max());
  const std::string max_json = "{\"huge\":" + max_text + "}";
  JsonDoc boundary_doc;
  assert(boundary_doc.parse(max_json.c_str(), max_json.size()));
  long huge = 0;
  assert(boundary_doc.get_int("huge", huge));
  assert(huge == std::numeric_limits<long>::max());

  const char* above_max = R"json({"huge":9223372036854775808})json";
  JsonDoc above_doc;
  assert(above_doc.parse(above_max, std::strlen(above_max)));
  assert(!above_doc.get_int("huge", huge));
}

void test_json_uint64_and_elements() {
  const char* json = R"json({
    "small": 42,
    "max": 18446744073709551615,
    "overflow": 18446744073709551616,
    "negative": -1,
    "fraction": 1.5,
    "exponent": 1e3,
    "text": "7",
    "names": ["alpha", "beta"],
    "empty": [],
    "sizes": [{"n": 18446744073709551615}, {"n": 1.5}, {"n": 7}],
    "items": [{"names": ["/docker-name", "second"]}, {"names": []}]
  })json";

  JsonDoc doc;
  assert(doc.parse(json, std::strlen(json)));

  uint64_t big = 0;
  assert(doc.get_uint64("small", big));
  assert(big == 42);
  assert(doc.get_uint64("max", big));
  assert(big == UINT64_MAX);
  assert(!doc.get_uint64("overflow", big));
  assert(!doc.get_uint64("negative", big));
  assert(!doc.get_uint64("fraction", big));
  assert(!doc.get_uint64("exponent", big));
  assert(!doc.get_uint64("text", big));
  assert(!doc.get_uint64("missing", big));

  assert(doc.get_uint64_at("sizes", 0, "n", big));
  assert(big == UINT64_MAX);
  assert(!doc.get_uint64_at("sizes", 1, "n", big));
  assert(doc.get_uint64_at("sizes", 2, "n", big));
  assert(big == 7);
  assert(!doc.get_uint64_at("sizes", 3, "n", big));

  char text[16];
  assert(doc.get_string_element("names", 0, text, sizeof(text)));
  assert(std::strcmp(text, "alpha") == 0);
  assert(doc.get_string_element("names", 1, text, sizeof(text)));
  assert(std::strcmp(text, "beta") == 0);
  assert(!doc.get_string_element("names", 2, text, sizeof(text)));
  assert(!doc.get_string_element("names", -1, text, sizeof(text)));
  assert(!doc.get_string_element("empty", 0, text, sizeof(text)));
  assert(!doc.get_string_element("missing", 0, text, sizeof(text)));
  assert(!doc.get_string_element("items", 0, text, sizeof(text)));
  assert(!doc.get_string_element("names", 0, text, 0));

  char tiny[3];
  assert(!doc.get_string_element("names", 0, tiny, sizeof(tiny)));

  assert(doc.get_string_element_at("items", 0, "names", 0, text, sizeof(text)));
  assert(std::strcmp(text, "/docker-name") == 0);
  assert(doc.get_string_element_at("items", 0, "names", 1, text, sizeof(text)));
  assert(std::strcmp(text, "second") == 0);
  assert(!doc.get_string_element_at("items", 0, "names", 2, text, sizeof(text)));
  assert(!doc.get_string_element_at("items", 1, "names", 0, text, sizeof(text)));
  assert(!doc.get_string_element_at("items", 0, "missing", 0, text, sizeof(text)));

  // The token array has a hard 8192-token ceiling; oversized JSON must fail
  // instead of growing memory without bound.
  std::string over_token_cap = "[";
  for (int i = 0; i < 9000; ++i) {
    if (i != 0) over_token_cap += ',';
    over_token_cap += std::to_string(i);
  }
  over_token_cap += "]";
  assert(!doc.parse(over_token_cap.c_str(), over_token_cap.size()));
}

void test_docker() {
  const char* containers = R"json([
    {"Id":"0123456789abcdef0123456789abcdef0123456789abcdef0123456789abcdef","Names":["/nginx"],"State":"running"},
    {"Id":"bbbb","Names":["/db"],"State":"exited"},
    {"Id":"cccc","Names":["/job"],"State":"paused"},
    {"Id":"dddd","Names":["/worker"],"State":"restarting"},
    {"Id":"eeee","Names":["/init"],"State":"created"},
    {"Id":"ffff","Names":["/extra"],"State":"running"}
  ])json";

  tablo::DockerContainerList list;
  assert(tablo::docker_parse_containers(containers, std::strlen(containers), list));
  assert(list.count == 6);
  assert(list.running == 2);
  assert(std::strcmp(list.items[0].id,
                     "0123456789abcdef0123456789abcdef0123456789abcdef0123456789abcdef") ==
         0);
  assert(std::strcmp(list.items[0].name, "nginx") == 0);
  assert(std::strcmp(list.items[0].state, "running") == 0);
  assert(std::strcmp(list.items[1].name, "db") == 0);
  assert(std::strcmp(list.items[4].state, "created") == 0);
  assert(std::strcmp(list.items[5].name, "extra") == 0);

  tablo::DockerInfo info;
  std::strcpy(info.containers[0].name, "stale");
  info.containers[4].name[0] = 'x';
  info.containers[4].name[1] = '\0';
  tablo::docker_apply_containers(list, info);
  assert(info.count == 6);
  assert(info.running == 2);
  assert(std::strcmp(info.containers[0].name, "nginx") == 0);
  assert(std::strcmp(info.containers[0].state, "up") == 0);
  assert(std::strcmp(info.containers[1].state, "down") == 0);
  assert(std::strcmp(info.containers[2].state, "paused") == 0);
  assert(std::strcmp(info.containers[3].state, "restart") == 0);
  assert(std::strcmp(info.containers[4].state, "down") == 0);
  assert(std::strcmp(info.containers[4].name, "init") == 0);
  assert(info.available_count == 6);
  assert(std::strcmp(info.available[5].name, "extra") == 0);

  const char* selected[2] = {"extra", "nginx"};
  tablo::docker_apply_selection(info, selected, 2);
  assert(info.selected_count == 2);
  assert(info.count == 2);
  assert(std::strcmp(info.selected[0], "extra") == 0);
  assert(std::strcmp(info.containers[0].name, "extra") == 0);
  assert(std::strcmp(info.containers[1].name, "nginx") == 0);

  const char* missing[1] = {"ghost"};
  tablo::docker_apply_selection(info, missing, 1);
  assert(info.selected_count == 1);
  assert(info.count == 0);

  tablo::docker_apply_selection(info, nullptr, 0);
  assert(info.selected_count == 0);
  assert(info.count == 6);
  assert(std::strcmp(info.containers[0].name, "nginx") == 0);

  const char* unknown_state =
      R"json([{"Id":"abc","Names":["/svc"],"State":"removing"}])json";
  tablo::DockerContainerList unknown;
  assert(tablo::docker_parse_containers(unknown_state, std::strlen(unknown_state),
                                        unknown));
  tablo::docker_apply_containers(unknown, info);
  assert(info.count == 1);
  assert(std::strcmp(info.containers[0].state, "removing") == 0);
  assert(info.containers[1].name[0] == '\0');
  assert(info.containers[1].state[0] == '\0');

  const char* no_names = R"json([{"Id":"0123456789abcdef","State":"running"}])json";
  tablo::DockerContainerList fallback;
  assert(tablo::docker_parse_containers(no_names, std::strlen(no_names), fallback));
  assert(fallback.items[0].name[0] == '\0');
  assert(std::strcmp(fallback.items[0].id, "0123456789abcdef") == 0);

  const char* unsafe_id =
      R"json([{"Id":"../../stats","Names":["/svc"],"State":"running"}])json";
  tablo::DockerContainerList unsafe;
  assert(tablo::docker_parse_containers(unsafe_id, std::strlen(unsafe_id),
                                        unsafe));
  assert(unsafe.items[0].id[0] == '\0');

  const std::string long_id_json =
      R"([{"Id":")" + std::string(70, 'a') +
      R"(","Names":["/long"],"State":"running"}])";
  tablo::DockerContainerList long_id;
  assert(tablo::docker_parse_containers(long_id_json.c_str(),
                                        long_id_json.size(), long_id));
  assert(long_id.items[0].id[0] == '\0');

  const std::string long_name_json =
      R"([{"Id":"0123456789abcdef","Names":["/)" + std::string(40, 'n') +
      R"("],"State":"running"}])";
  tablo::DockerContainerList long_name;
  assert(tablo::docker_parse_containers(long_name_json.c_str(),
                                        long_name_json.size(), long_name));
  assert(long_name.count == 1);
  assert(long_name.items[0].name[0] == '\0');
  tablo::DockerInfo long_name_info;
  tablo::docker_apply_containers(long_name, long_name_info);
  assert(long_name_info.count == 1);
  assert(long_name_info.containers[0].name[0] == '\0');
  assert(std::strcmp(long_name_info.containers[0].state, "up") == 0);

  std::string many = "[";
  for (int i = 0; i < 20; ++i) {
    if (i != 0) {
      many += ',';
    }
    many += "{\"Id\":\"id";
    many += std::to_string(i);
    many += "\",\"Names\":[\"/c";
    many += std::to_string(i);
    many += "\"],\"State\":\"";
    many += (i % 2 == 0) ? "running" : "exited";
    many += "\"}";
  }
  many += "]";
  tablo::DockerContainerList capped;
  assert(tablo::docker_parse_containers(many.c_str(), many.size(), capped));
  assert(capped.count == tablo::kMaxDockerSummaries);
  assert(capped.running == 10);
  assert(std::strcmp(capped.items[15].name, "c15") == 0);

  // Regression: real /containers/json responses can exceed the old 24 KiB
  // body cap and 4096-token parser cap. This payload is ~60 KiB and needs
  // ~6.5k tokens, while remaining below the new 64 KiB / 8192-token limits.
  constexpr int kLargeContainerCount = 72;
  constexpr int kLargeLabelCount = 20;
  std::string large = "[";
  for (int i = 0; i < kLargeContainerCount; ++i) {
    char id[65] = {};
    char image_id[72] = {};
    std::snprintf(id, sizeof(id), "%064llx",
                  static_cast<unsigned long long>(i));
    std::snprintf(image_id, sizeof(image_id), "sha256:%064llx",
                  static_cast<unsigned long long>(i + 1));
    if (i != 0) large += ',';
    large += "{\"Id\":\"";
    large += id;
    large += "\",\"Names\":[\"/c";
    large += std::to_string(i);
    large += "\"],\"Image\":\"registry.example.test/t/s:2026.11\",\"ImageID\":\"";
    large += image_id;
    large += "\",\"Command\":\"/s --config /etc/s/config.yaml\",\"Created\":";
    large += std::to_string(1795900000 + i);
    large += ",\"Ports\":[{\"IP\":\"0.0.0.0\",\"PrivatePort\":8080,"
             "\"PublicPort\":";
    large += std::to_string(18080 + i);
    large += ",\"Type\":\"tcp\"}],\"Labels\":{";
    for (int j = 0; j < kLargeLabelCount; ++j) {
      if (j != 0) large += ',';
      large += "\"k" + std::to_string(j) + "\":\"v" +
               std::to_string(j) + "\"";
    }
    large += "},\"State\":\"";
    large += (i % 2 == 0) ? "running" : "exited";
    large += "\",\"Status\":\"";
    large += (i % 2 == 0) ? "Up 2 hours" : "Exited (0) 2 hours ago";
    large += "\",\"HostConfig\":{\"NetworkMode\":\"bridge\"},";
    large += "\"NetworkSettings\":{\"Networks\":{\"n\":{"
             "\"NetworkID\":\"0123456789abcdef\","
             "\"EndpointID\":\"0123456789abcdef\","
             "\"Gateway\":\"192.0.2.1\","
             "\"IPAddress\":\"192.0.2.2\","
             "\"IPPrefixLen\":16}}}}";
  }
  large += "]";
  assert(large.size() > 58U * 1024U);
  assert(large.size() < 64U * 1024U);
  tablo::DockerContainerList large_list;
  assert(tablo::docker_parse_containers(large.c_str(), large.size(),
                                        large_list));
  assert(large_list.count == tablo::kMaxDockerSummaries);
  assert(large_list.running == 36);
  assert(std::strcmp(large_list.items[0].name, "c0") == 0);
  assert(std::strcmp(large_list.items[15].name, "c15") == 0);

  const char* empty = "[]";
  tablo::DockerContainerList empty_list;
  assert(tablo::docker_parse_containers(empty, std::strlen(empty), empty_list));
  assert(empty_list.count == 0);
  assert(empty_list.running == 0);

  const char* not_array = R"json({"Id":"abc"})json";
  assert(!tablo::docker_parse_containers(not_array, std::strlen(not_array), empty_list));
  assert(!tablo::docker_parse_containers("{", 1, empty_list));

  const char* info_json = R"json({"NCPU":8,"MemTotal":17179869184})json";
  tablo::DockerSystemInfo system;
  assert(tablo::docker_parse_info(info_json, std::strlen(info_json), system));
  assert(system.ncpu == 8);
  assert(system.mem_total == 17179869184ULL);

  const char* info_missing = R"json({"NCPU":8})json";
  assert(!tablo::docker_parse_info(info_missing, std::strlen(info_missing), system));
  const char* info_fraction = R"json({"NCPU":8.5,"MemTotal":1024})json";
  assert(!tablo::docker_parse_info(info_fraction, std::strlen(info_fraction), system));

  const char* stats = R"json({
    "cpu_stats":{"cpu_usage":{"total_usage":1000000},"system_cpu_usage":5000000,"online_cpus":8},
    "precpu_stats":{"cpu_usage":{"total_usage":900000},"system_cpu_usage":4900000},
    "memory_stats":{"usage":123456789}
  })json";
  tablo::DockerStats parsed;
  assert(tablo::docker_parse_stats(stats, std::strlen(stats), parsed));
  assert(parsed.cpu_total == 1000000);
  assert(parsed.pre_cpu_total == 900000);
  assert(parsed.system_total == 5000000);
  assert(parsed.pre_system_total == 4900000);
  assert(parsed.online_cpus == 8);
  assert(parsed.mem_usage == 123456789);

  const char* stats_no_pre = R"json({
    "cpu_stats":{"cpu_usage":{"total_usage":7},"system_cpu_usage":70,"online_cpus":2},
    "memory_stats":{"usage":99}
  })json";
  assert(tablo::docker_parse_stats(stats_no_pre, std::strlen(stats_no_pre), parsed));
  assert(parsed.cpu_total == 7);
  assert(parsed.pre_cpu_total == 0);
  assert(parsed.pre_system_total == 0);
  assert(parsed.mem_usage == 99);

  const char* stats_memory_only = R"json({"memory_stats":{"usage":10}})json";
  assert(!tablo::docker_parse_stats(stats_memory_only,
                                    std::strlen(stats_memory_only), parsed));
}

void test_transmission() {
  char request[256];
  const char* expected_stats = R"json({"method":"session-stats"})json";
  const size_t stats_len =
      tablo::transmission_build_stats_request(request, sizeof(request));
  assert(stats_len == std::strlen(expected_stats));
  assert(std::strcmp(request, expected_stats) == 0);

  const char* expected_torrents =
      R"json({"method":"torrent-get","arguments":{"ids":"recently-active","fields":["name","status","sizeWhenDone","leftUntilDone","downloadSpeed","uploadSpeed"]}})json";
  const size_t torrents_len =
      tablo::transmission_build_torrent_request(request, sizeof(request));
  assert(torrents_len == std::strlen(expected_torrents));
  assert(std::strcmp(request, expected_torrents) == 0);

  char tiny[8];
  assert(tablo::transmission_build_stats_request(tiny, sizeof(tiny)) == 0);
  assert(tiny[0] == '\0');
  assert(tablo::transmission_build_torrent_request(tiny, sizeof(tiny)) == 0);
  assert(tiny[0] == '\0');
  assert(tablo::transmission_build_stats_request(nullptr, 0) == 0);

  const char* session = R"json({
    "result":"success",
    "arguments":{"activeTorrentCount":2,"torrentCount":5,"downloadSpeed":123456,"uploadSpeed":7890}
  })json";
  tablo::TransmissionInfo transmission;
  transmission.enabled = true;
  std::strcpy(transmission.url, "http://192.0.2.10:9091");
  assert(tablo::transmission_parse_session_stats(session, std::strlen(session),
                                                 transmission));
  assert(transmission.active == 2);
  assert(transmission.queued == 3);
  assert(transmission.down_bps == 123456);
  assert(transmission.up_bps == 7890);
  assert(transmission.enabled);
  assert(std::strcmp(transmission.url, "http://192.0.2.10:9091") == 0);

  const char* more_active = R"json({"arguments":{
    "activeTorrentCount":7,"torrentCount":2,"downloadSpeed":0,"uploadSpeed":0
  }})json";
  assert(tablo::transmission_parse_session_stats(more_active,
                                                 std::strlen(more_active),
                                                 transmission));
  assert(transmission.active == 7);
  assert(transmission.queued == 0);

  assert(!tablo::transmission_parse_session_stats(
      R"json({"result":"success"})json", 20, transmission));
  assert(!tablo::transmission_parse_session_stats("{}", 2, transmission));

  const char* torrents = R"json({"arguments":{"torrents":[
    {"name":"waiting","status":3,"sizeWhenDone":100,"leftUntilDone":50},
    {"name":"chosen","status":4,"sizeWhenDone":1000,"leftUntilDone":400},
    {"name":"seeding","status":6,"sizeWhenDone":200,"leftUntilDone":0},
    {"name":"downloading-later","status":4,"sizeWhenDone":500,"leftUntilDone":500}
  ]}})json";
  assert(tablo::transmission_parse_torrents(torrents, std::strlen(torrents),
                                            transmission));
  assert(transmission.torrent_valid);
  assert(std::strcmp(transmission.torrent_name, "chosen") == 0);
  assert(transmission.total_bytes == 1000);
  assert(transmission.downloaded_bytes == 600);
  assert(transmission.progress_pct == 60);

  const char* checking_only = R"json({"arguments":{"torrents":[
    {"name":"stopped","status":0,"sizeWhenDone":10,"leftUntilDone":10},
    {"name":"checking","status":1,"sizeWhenDone":40,"leftUntilDone":10}
  ]}})json";
  assert(tablo::transmission_parse_torrents(checking_only,
                                            std::strlen(checking_only),
                                            transmission));
  assert(!transmission.torrent_valid);
  assert(transmission.torrent_name[0] == '\0');
  assert(transmission.downloaded_bytes == 0);
  assert(transmission.progress_pct == 0);

  const char* waiting_only = R"json({"arguments":{"torrents":[
    {"name":"waiting","status":3,"sizeWhenDone":100,"leftUntilDone":50}
  ]}})json";
  transmission.torrent_valid = true;
  std::strcpy(transmission.torrent_name, "stale");
  transmission.total_bytes = 100;
  assert(tablo::transmission_parse_torrents(waiting_only,
                                            std::strlen(waiting_only),
                                            transmission));
  assert(!transmission.torrent_valid);
  assert(transmission.torrent_name[0] == '\0');
  assert(transmission.total_bytes == 0);

  const char* first_fallback = R"json({"arguments":{"torrents":[
    {"name":"first","status":0,"sizeWhenDone":0,"leftUntilDone":5}
  ]}})json";
  assert(tablo::transmission_parse_torrents(first_fallback,
                                            std::strlen(first_fallback),
                                            transmission));
  assert(!transmission.torrent_valid);
  assert(transmission.torrent_name[0] == '\0');
  assert(transmission.total_bytes == 0);
  assert(transmission.downloaded_bytes == 0);
  assert(transmission.progress_pct == 0);

  const char* long_name = R"json({"arguments":{"torrents":[
    {"name":"0123456789012345678901234567890123456789012345678901234567890123456789","status":4,"sizeWhenDone":10,"leftUntilDone":0}
  ]}})json";
  assert(tablo::transmission_parse_torrents(long_name, std::strlen(long_name),
                                            transmission));
  assert(std::strlen(transmission.torrent_name) ==
         sizeof(transmission.torrent_name) - 1);

  transmission.torrent_valid = true;
  std::strcpy(transmission.torrent_name, "stale");
  assert(tablo::transmission_parse_torrents(
      R"json({"arguments":{"torrents":[]}})json",
      std::strlen(R"json({"arguments":{"torrents":[]}})json"), transmission));
  assert(!transmission.torrent_valid);
  assert(transmission.torrent_name[0] == '\0');
  assert(!tablo::transmission_parse_torrents(
      R"json({"arguments":{}})json", 16, transmission));
  assert(!tablo::transmission_parse_torrents(
      R"json({"result":"success"})json", 20, transmission));
}

void test_opencode() {
  const char* json = R"json({
    "status":"degraded",
    "stale":false,
    "peak":true,
    "components":{
      "inference":"operational",
      "go":"outage"
    },
    "usage":{
      "rolling":{"remaining":75},
      "weekly":{"remaining":40},
      "monthly":{"remaining":0}
    }
  })json";

  tablo::OpenCodeInfo opencode;
  opencode.enabled = true;
  std::strcpy(opencode.url, "http://192.0.2.20:8000/status");
  assert(tablo::opencode_parse_status(json, std::strlen(json), opencode));
  assert(std::strcmp(opencode.overall, "degraded") == 0);
  assert(!opencode.stale);
  assert(opencode.peak);
  assert(std::strcmp(opencode.components[0], "operational") == 0);
  assert(std::strcmp(opencode.components[1], "outage") == 0);
  assert(opencode.usage[0].valid && opencode.usage[0].remaining_pct == 75);
  assert(opencode.usage[1].valid && opencode.usage[1].remaining_pct == 40);
  assert(opencode.usage[2].valid && opencode.usage[2].remaining_pct == 0);
  assert(opencode.enabled);
  assert(std::strcmp(opencode.url, "http://192.0.2.20:8000/status") == 0);

  const char* used_percent = R"json({
    "status":"operational",
    "usage":{
      "rolling":{"percent":30},
      "weekly":{"percent":100},
      "monthly":{"percent":150}
    }
  })json";
  assert(tablo::opencode_parse_status(used_percent,
                                      std::strlen(used_percent), opencode));
  assert(opencode.usage[0].valid && opencode.usage[0].remaining_pct == 70);
  assert(opencode.usage[1].valid && opencode.usage[1].remaining_pct == 0);
  assert(opencode.usage[2].valid && opencode.usage[2].remaining_pct == 0);

  const char* fractional = R"json({
    "status":"operational",
    "usage":{
      "rolling":{"percent":30.4},
      "weekly":{"remaining":12.4},
      "monthly":{"percent":-10}
    }
  })json";
  assert(tablo::opencode_parse_status(fractional,
                                      std::strlen(fractional), opencode));
  assert(opencode.usage[0].valid && opencode.usage[0].remaining_pct == 70);
  assert(opencode.usage[1].valid && opencode.usage[1].remaining_pct == 12);
  assert(opencode.usage[2].valid && opencode.usage[2].remaining_pct == 100);

  const char* missing = R"json({"status":"operational"})json";
  assert(tablo::opencode_parse_status(missing, std::strlen(missing), opencode));
  assert(std::strcmp(opencode.components[0], "unknown") == 0);
  assert(!opencode.peak);
  assert(std::strcmp(opencode.components[1], "unknown") == 0);
  assert(!opencode.usage[0].valid);
  assert(!opencode.usage[1].valid);
  assert(!opencode.usage[2].valid);

  const char* stale = R"json({"status":"outage","stale":true,"components":{}})json";
  assert(tablo::opencode_parse_status(stale, std::strlen(stale), opencode));
  assert(opencode.stale);
  assert(std::strcmp(opencode.overall, "outage") == 0);

  const char long_status[] =
      R"json({"status":"operational","components":{"inference":"very-long-component-status"}})json";
  assert(tablo::opencode_parse_status(long_status, std::strlen(long_status),
                                      opencode));
  assert(std::strcmp(opencode.components[0], "unknown") == 0);
  assert(std::strcmp(opencode.components[1], "unknown") == 0);

  const char long_overall[] =
      R"json({"status":"under_maintenance"})json";
  assert(tablo::opencode_parse_status(long_overall,
                                      std::strlen(long_overall), opencode));
  assert(std::strcmp(opencode.overall, "unknown") == 0);

  assert(!tablo::opencode_parse_status("{}", 2, opencode));
  const char bad_status[] = R"json({"status":5})json";
  assert(!tablo::opencode_parse_status(bad_status, std::strlen(bad_status),
                                       opencode));
  assert(!tablo::opencode_parse_status("[]", 2, opencode));
  assert(!tablo::opencode_parse_status("{", 1, opencode));

  assert(tablo::opencode_used_percent(25) == 75);
  assert(tablo::opencode_used_percent(100) == 0);
  assert(tablo::opencode_used_percent(0) == 100);
  assert(tablo::opencode_used_percent(200) == 0);
}

void test_miio() {
  uint8_t token[tablo::kMiioTokenBytes] = {};
  assert(tablo::miio_parse_token("0123456789abcdef0123456789ABCDEF", token));
  assert(token[0] == 0x01 && token[15] == 0xEF);
  assert(!tablo::miio_parse_token("0123456789abcdef", token));
  assert(!tablo::miio_parse_token("0123456789abcdef0123456789abcdeZ", token));
  assert(!tablo::miio_parse_token("", token));

  assert(tablo::miio_valid_ipv4("192.0.2.50"));
  assert(tablo::miio_valid_ipv4("0.0.0.0"));
  assert(tablo::miio_valid_ipv4("255.255.255.255"));
  assert(!tablo::miio_valid_ipv4("192.0.2"));
  assert(!tablo::miio_valid_ipv4("192.0.2.256"));
  assert(!tablo::miio_valid_ipv4("192.0.2.1 "));
  assert(!tablo::miio_valid_ipv4("purifier.local"));

  const tablo::MiioMapping* mb3 =
      tablo::miio_mapping_for_model("zhimi.airpurifier.mb3");
  assert(mb3 != nullptr && !mb3->legacy_get_prop);
  assert(mb3->power_siid == 2 && mb3->power_piid == 2);
  assert(mb3->fan_siid == 2 && mb3->fan_piid == 4);
  assert(mb3->aqi_siid == 3 && mb3->aqi_piid == 6);

  const tablo::MiioMapping* mb4 =
      tablo::miio_mapping_for_model("zhimi.airp.mb4a");
  assert(mb4 != nullptr && mb4->power_piid == 1 && mb4->aqi_piid == 4);
  assert(mb4->temperature_siid == 0);

  const tablo::MiioMapping* va2 =
      tablo::miio_mapping_for_model("zhimi.airp.mb5");
  assert(va2 != nullptr && va2->humidity_siid == 3 && va2->filter_piid == 1);

  const tablo::MiioMapping* legacy =
      tablo::miio_mapping_for_model("zhimi.airpurifier.mc1");
  assert(legacy != nullptr && legacy->legacy_get_prop);
  assert(tablo::miio_model_supported("zhimi.airpurifier.mc1"));
  assert(tablo::miio_model_supported("zhimi.airp.mb5"));
  assert(tablo::miio_model_supported("zhimi.airp.rma3"));
  assert(!tablo::miio_model_supported("some.unknown.model"));

  char request[1024];
  const size_t request_len =
      tablo::miio_build_get_properties(7, *va2, request, sizeof(request));
  assert(request_len > 0);
  assert(std::strstr(request, "\"method\":\"get_properties\"") != nullptr);
  assert(std::strstr(request, "\"did\":\"power\",\"siid\":2,\"piid\":1") !=
         nullptr);
  assert(std::strstr(request, "\"did\":\"humidity\",\"siid\":3,\"piid\":1") !=
         nullptr);
  assert(std::strstr(request, "\"did\":\"tvoc\"") == nullptr);

  char legacy_request[256];
  assert(tablo::miio_build_get_prop(8, legacy_request,
                                    sizeof(legacy_request)) > 0);
  assert(std::strstr(legacy_request, "\"method\":\"get_prop\"") != nullptr);

  const char* miot_response = R"json({
    "id": 7,
    "result": [
      {"did":"power","siid":2,"piid":1,"code":0,"value":true},
      {"did":"mode","siid":2,"piid":4,"code":0,"value":2},
      {"did":"fan_level","siid":2,"piid":5,"code":0,"value":3},
      {"did":"humidity","siid":3,"piid":1,"code":0,"value":45},
      {"did":"temperature","siid":3,"piid":7,"code":0,"value":22.6},
      {"did":"aqi","siid":3,"piid":4,"code":0,"value":12},
      {"did":"filter_life","siid":4,"piid":1,"code":0,"value":81},
      {"did":"buzzer","siid":6,"piid":1,"code":-4001}
    ]
  })json";
  tablo::MiioReading reading;
  assert(tablo::miio_parse_miot_properties(miot_response,
                                           std::strlen(miot_response),
                                           reading));
  assert(reading.has_power && reading.power);
  assert(reading.mode == 2 && reading.fan_level == 3);
  assert(reading.has_humidity && reading.humidity == 45);
  assert(reading.has_temperature && reading.temperature == 23);
  assert(reading.pm25 == 12 && reading.filter_life == 81);

  const char* legacy_response =
      R"json({"id":8,"result":["on","auto",18,46,234,64]})json";
  assert(tablo::miio_parse_legacy_props(legacy_response,
                                        std::strlen(legacy_response),
                                        reading));
  assert(reading.has_power && reading.power);
  assert(reading.mode == 0);
  assert(reading.pm25 == 18);
  assert(reading.humidity == 46);
  assert(reading.temperature == 23);
  assert(reading.filter_life == 64);

  const char* info =
      R"json({"id":9,"result":{"model":"zhimi.airp.mb5","fw_ver":"1.0"}})json";
  char model[32] = {};
  assert(tablo::miio_parse_model(info, std::strlen(info), model,
                                 sizeof(model)));
  assert(std::strcmp(model, "zhimi.airp.mb5") == 0);

  assert(std::strcmp(tablo::miio_mode_text(0), "Авто") == 0);
  assert(std::strcmp(tablo::miio_quality_text(8), "Чисто") == 0);
  assert(std::strcmp(tablo::miio_quality_text(200), "Опасно") == 0);
}

void test_settings_json() {
  const char* json = R"json({
    "config_version": 1,
    "wifi_ssid": "test-net",
    "wifi_password": "test-pass-123",
    "admin_user": "admin",
    "admin_password": "strong-pass-123",
    "timezone": "MSK-3",
    "weather_lat": "55.75",
    "weather_lon": "37.61",
    "ping_gw": "192.0.2.1",
    "ping_vps": "198.51.100.10",
    "ping_dns": "203.0.113.53",
    "ota_manifest_url": "https://example.com/manifest.json",
    "note": "test note",
    "brightness": 42,
    "evening_brightness": 39,
    "night_brightness": 21,
    "backlight_pwm_hz": 5000,
    "backlight_min_duty": 25,
    "night_mode": true,
    "auto_ota": false,
    "weather_enabled": false,
    "date_format": 2,
    "note_enabled": false,
    "night_schedule_enabled": true,
    "evening_start": "18:00",
    "night_start": "23:00",
    "day_start": "07:00",
    "unknown": "ignored"
  })json";

  Settings out;
  char error[192] = {};
  assert(tablo::parse_settings_json(json, std::strlen(json), out, error, sizeof(error)));
  assert(std::strcmp(out.wifi_ssid, "test-net") == 0);
  assert(std::strcmp(out.wifi_password, "test-pass-123") == 0);
  assert(std::strcmp(out.admin_user, "admin") == 0);
  assert(std::strcmp(out.admin_password, "strong-pass-123") == 0);
  assert(std::strcmp(out.weather_lat, "55.75") == 0);
  assert(std::strcmp(out.weather_lon, "37.61") == 0);
  assert(std::strcmp(out.ping_dns, "203.0.113.53") == 0);
  assert(out.brightness == 42);
  assert(out.evening_brightness == 39);
  assert(out.night_brightness == 21);
  assert(out.backlight_pwm_hz == 5000);
  assert(out.backlight_min_duty == 25);
  assert(out.night_mode);
  assert(!out.auto_ota);
  assert(!out.weather_enabled);
  assert(out.date_format == tablo::DateFormat::Numeric);
  assert(!out.note_enabled);
  assert(out.schedule.enabled);
  assert(out.schedule.evening_min == 18U * 60U);
  assert(out.schedule.night_min == 23U * 60U);
  assert(out.schedule.day_min == 7U * 60U);
  assert(!tablo::settings_need_setup(out));

  /* The empty template is not applyable: required fields must be filled. */
  const char* example = tablo::settings_example_json();
  assert(example != nullptr);
  assert(std::strstr(example, "\"brightness\"") != nullptr);
  assert(std::strstr(example, "\"evening_brightness\"") != nullptr);
  assert(std::strstr(example, "\"night_brightness\"") != nullptr);
  assert(std::strstr(example, "\"backlight_pwm_hz\"") != nullptr);
  assert(std::strstr(example, "\"backlight_min_duty\"") != nullptr);
  assert(std::strstr(example, "\"purifier_enabled\"") != nullptr);
  assert(std::strstr(example, "\"purifier_token\"") != nullptr);
  assert(std::strstr(example, "\"tablo-config.example.json\"") == nullptr);
  Settings template_out;
  error[0] = '\0';
  assert(!tablo::parse_settings_json(example, std::strlen(example), template_out, error,
                                    sizeof(error)));
  assert(std::strstr(error, "wifi_ssid") != nullptr);

  /* UTF-8 BOM and CRLF are accepted. */
  std::string bom = "\xEF\xBB\xBF";
  bom += json;
  Settings bom_out;
  assert(tablo::parse_settings_json(bom.c_str(), bom.size(), bom_out, error,
                                   sizeof(error)));

  /* Missing optional keys keep defaults. */
  const char* minimal =
      R"json({"wifi_ssid":"net","admin_user":"admin","admin_password":"strong-pass-123"})json";
  Settings minimal_out;
  assert(tablo::parse_settings_json(minimal, std::strlen(minimal), minimal_out, error,
                                    sizeof(error)));
  assert(std::strcmp(minimal_out.timezone, "MSK-3") == 0);
  assert(minimal_out.brightness == 80);
  assert(minimal_out.evening_brightness == 48);
  assert(minimal_out.night_brightness == 20);
  assert(minimal_out.backlight_pwm_hz == 1000);
  assert(minimal_out.backlight_min_duty == 14);
  assert(minimal_out.auto_ota);

  /* Oversized values are rejected, not silently truncated. */
  const char* long_user =
      R"json({"wifi_ssid":"net","admin_user":"1234567890123456789012345678901234567890","admin_password":"strong-pass-123"})json";
  assert(!tablo::parse_settings_json(long_user, std::strlen(long_user), out, error,
                                     sizeof(error)));
  assert(std::strstr(error, "admin_user") != nullptr);

  const char* bad_type =
      R"json({"wifi_ssid":"net","admin_user":"admin","admin_password":"strong-pass-123","brightness":"80"})json";
  assert(!tablo::parse_settings_json(bad_type, std::strlen(bad_type), out, error,
                                     sizeof(error)));
  assert(std::strstr(error, "brightness") != nullptr);

  const char* bad_brightness =
      R"json({"wifi_ssid":"net","admin_user":"admin","admin_password":"strong-pass-123","brightness":-1})json";
  assert(!tablo::parse_settings_json(bad_brightness, std::strlen(bad_brightness), out,
                                     error, sizeof(error)));

  const char* bad_evening_brightness =
      R"json({"wifi_ssid":"net","admin_user":"admin","admin_password":"strong-pass-123","evening_brightness":101})json";
  assert(!tablo::parse_settings_json(bad_evening_brightness,
                                     std::strlen(bad_evening_brightness), out,
                                     error, sizeof(error)));
  assert(std::strstr(error, "evening_brightness") != nullptr);

  const char* bad_version =
      R"json({"config_version":2,"wifi_ssid":"net","admin_user":"admin","admin_password":"strong-pass-123"})json";
  assert(!tablo::parse_settings_json(bad_version, std::strlen(bad_version), out, error,
                                     sizeof(error)));
  assert(std::strstr(error, "config_version") != nullptr);

  const char* float_version =
      R"json({"config_version":1.4,"wifi_ssid":"net","admin_user":"admin","admin_password":"strong-pass-123"})json";
  assert(!tablo::parse_settings_json(float_version, std::strlen(float_version), out,
                                     error, sizeof(error)));
  assert(std::strstr(error, "config_version") != nullptr);

  const char* fractional_brightness =
      R"json({"wifi_ssid":"net","admin_user":"admin","admin_password":"strong-pass-123","brightness":80.5})json";
  assert(!tablo::parse_settings_json(fractional_brightness,
                                     std::strlen(fractional_brightness), out, error,
                                     sizeof(error)));
  assert(std::strstr(error, "brightness") != nullptr);

  const char* bad_pwm_low =
      R"json({"wifi_ssid":"net","admin_user":"admin","admin_password":"strong-pass-123","backlight_pwm_hz":99})json";
  assert(!tablo::parse_settings_json(bad_pwm_low, std::strlen(bad_pwm_low), out,
                                     error, sizeof(error)));
  assert(std::strstr(error, "backlight_pwm_hz") != nullptr);
  const char* bad_pwm_high =
      R"json({"wifi_ssid":"net","admin_user":"admin","admin_password":"strong-pass-123","backlight_pwm_hz":20001})json";
  assert(!tablo::parse_settings_json(bad_pwm_high, std::strlen(bad_pwm_high), out,
                                     error, sizeof(error)));
  assert(std::strstr(error, "backlight_pwm_hz") != nullptr);
  const char* fractional_pwm =
      R"json({"wifi_ssid":"net","admin_user":"admin","admin_password":"strong-pass-123","backlight_pwm_hz":1000.5})json";
  assert(!tablo::parse_settings_json(fractional_pwm, std::strlen(fractional_pwm),
                                     out, error, sizeof(error)));
  assert(std::strstr(error, "backlight_pwm_hz") != nullptr);
  const char* bad_min_duty_low =
      R"json({"wifi_ssid":"net","admin_user":"admin","admin_password":"strong-pass-123","backlight_min_duty":0})json";
  assert(!tablo::parse_settings_json(bad_min_duty_low,
                                     std::strlen(bad_min_duty_low), out, error,
                                     sizeof(error)));
  assert(std::strstr(error, "backlight_min_duty") != nullptr);
  const char* bad_min_duty_high =
      R"json({"wifi_ssid":"net","admin_user":"admin","admin_password":"strong-pass-123","backlight_min_duty":101})json";
  assert(!tablo::parse_settings_json(bad_min_duty_high,
                                     std::strlen(bad_min_duty_high), out, error,
                                     sizeof(error)));
  assert(std::strstr(error, "backlight_min_duty") != nullptr);

  const char* half_weather =
      R"json({"wifi_ssid":"net","admin_user":"admin","admin_password":"strong-pass-123","weather_lat":"55.75"})json";
  assert(!tablo::parse_settings_json(half_weather, std::strlen(half_weather), out, error,
                                     sizeof(error)));
  assert(std::strstr(error, "weather_lon") != nullptr);

  const char* http_ota =
      R"json({"wifi_ssid":"net","admin_user":"admin","admin_password":"strong-pass-123","ota_manifest_url":"http://example.com/manifest.json"})json";
  assert(!tablo::parse_settings_json(http_ota, std::strlen(http_ota), out, error,
                                     sizeof(error)));
  assert(std::strstr(error, "ota_manifest_url") != nullptr);

  const char* weak_admin =
      R"json({"wifi_ssid":"net","admin_user":"admin","admin_password":"short"})json";
  assert(!tablo::parse_settings_json(weak_admin, std::strlen(weak_admin), out, error,
                                     sizeof(error)));
  assert(std::strstr(error, "admin_password") != nullptr);

  const char* bad_schedule =
      R"json({"wifi_ssid":"net","admin_user":"admin","admin_password":"strong-pass-123","night_schedule_enabled":true,"evening_start":"23:00","night_start":"18:00","day_start":"07:00"})json";
  assert(!tablo::parse_settings_json(bad_schedule, std::strlen(bad_schedule), out, error,
                                     sizeof(error)));
  assert(std::strstr(error, "Расписание") != nullptr);

  const char* bad_schedule_time =
      R"json({"wifi_ssid":"net","admin_user":"admin","admin_password":"strong-pass-123","evening_start":"25:00"})json";
  assert(!tablo::parse_settings_json(bad_schedule_time,
                                     std::strlen(bad_schedule_time), out, error,
                                     sizeof(error)));
  assert(std::strstr(error, "evening_start") != nullptr);

  const char* nul_in_string =
      R"json({"wifi_ssid":"net","admin_user":"adm\u0000in","admin_password":"strong-pass-123"})json";
  assert(!tablo::parse_settings_json(nul_in_string, std::strlen(nul_in_string), out,
                                     error, sizeof(error)));
  assert(std::strstr(error, "admin_user") != nullptr);

  assert(!tablo::parse_settings_json("{}", 2, out, error, sizeof(error)));
  assert(std::strstr(error, "Пустой конфиг") != nullptr);
  assert(!tablo::parse_settings_json("", 0, out, error, sizeof(error)));

  const char* purifier =
      R"json({"wifi_ssid":"net","admin_user":"admin","admin_password":"strong-pass-123","purifier_enabled":true,"purifier_ip":"192.0.2.50","purifier_token":"0123456789abcdef0123456789abcdef"})json";
  assert(tablo::parse_settings_json(purifier, std::strlen(purifier), out, error,
                                    sizeof(error)));
  assert(out.purifier_enabled);
  assert(std::strcmp(out.purifier_ip, "192.0.2.50") == 0);
  assert(std::strlen(out.purifier_token) == 32);

  const char* bad_token =
      R"json({"wifi_ssid":"net","admin_user":"admin","admin_password":"strong-pass-123","purifier_token":"not-a-token"})json";
  assert(!tablo::parse_settings_json(bad_token, std::strlen(bad_token), out,
                                     error, sizeof(error)));
  assert(std::strstr(error, "purifier_token") != nullptr);

  const char* bad_ip =
      R"json({"wifi_ssid":"net","admin_user":"admin","admin_password":"strong-pass-123","purifier_ip":"192.0.2.999"})json";
  assert(!tablo::parse_settings_json(bad_ip, std::strlen(bad_ip), out, error,
                                     sizeof(error)));
  assert(std::strstr(error, "purifier_ip") != nullptr);

  const char* enabled_without_token =
      R"json({"wifi_ssid":"net","admin_user":"admin","admin_password":"strong-pass-123","purifier_enabled":true,"purifier_ip":"192.0.2.50"})json";
  assert(!tablo::parse_settings_json(enabled_without_token,
                                     std::strlen(enabled_without_token), out,
                                     error, sizeof(error)));
  assert(std::strstr(error, "Очиститель") != nullptr);

  assert(std::strstr(example, "\"rotation_interval_s\"") != nullptr);
  assert(std::strstr(example, "\"docker_url\"") != nullptr);
  assert(std::strstr(example, "\"transmission_url\"") != nullptr);
  assert(std::strstr(example, "\"opencode_url\"") != nullptr);

  const char* services =
      R"json({"wifi_ssid":"net","admin_user":"admin","admin_password":"strong-pass-123","rotation_enabled":true,"rotation_interval_s":15,"purifier_interval_s":600,"docker_enabled":true,"docker_url":"http://192.0.2.10:2375","docker_token":"docker-token","docker_interval_s":60,"transmission_enabled":true,"transmission_url":"http://192.0.2.11:9091/transmission/rpc","transmission_user":"user","transmission_password":"pass","transmission_interval_s":15,"opencode_enabled":true,"opencode_url":"http://192.0.2.13:8099/status","opencode_token":"opencode-token","opencode_interval_s":60})json";
  assert(tablo::parse_settings_json(services, std::strlen(services), out, error,
                                    sizeof(error)));
  assert(out.rotation_enabled);
  assert(out.rotation_interval_s == 15);
  assert(out.purifier_interval_s == 600);
  assert(out.docker_enabled);
  assert(std::strcmp(out.docker_url, "http://192.0.2.10:2375") == 0);
  assert(std::strcmp(out.docker_token, "docker-token") == 0);
  assert(out.transmission_enabled);
  assert(std::strcmp(out.transmission_user, "user") == 0);
  assert(std::strcmp(out.transmission_password, "pass") == 0);
  assert(out.opencode_enabled);
  assert(std::strcmp(out.opencode_token, "opencode-token") == 0);

  const char* bad_docker_url =
      R"json({"wifi_ssid":"net","admin_user":"admin","admin_password":"strong-pass-123","docker_enabled":true,"docker_url":"192.0.2.10:2375"})json";
  assert(!tablo::parse_settings_json(bad_docker_url,
                                     std::strlen(bad_docker_url), out, error,
                                     sizeof(error)));
  assert(std::strstr(error, "docker_url") != nullptr);

  const char* enabled_without_url =
      R"json({"wifi_ssid":"net","admin_user":"admin","admin_password":"strong-pass-123","opencode_enabled":true})json";
  assert(!tablo::parse_settings_json(enabled_without_url,
                                     std::strlen(enabled_without_url), out,
                                     error, sizeof(error)));
  assert(std::strstr(error, "OpenCode") != nullptr);

  const char* bad_rotation =
      R"json({"wifi_ssid":"net","admin_user":"admin","admin_password":"strong-pass-123","rotation_interval_s":301})json";
  assert(!tablo::parse_settings_json(bad_rotation,
                                     std::strlen(bad_rotation), out, error,
                                     sizeof(error)));
  assert(std::strstr(error, "rotation_interval_s") != nullptr);

  const char* userinfo_url =
      R"json({"wifi_ssid":"net","admin_user":"admin","admin_password":"strong-pass-123","docker_url":"http://user:pass@192.0.2.10:2375"})json";
  assert(!tablo::parse_settings_json(userinfo_url, std::strlen(userinfo_url),
                                     out, error, sizeof(error)));
  assert(std::strstr(error, "docker_url") != nullptr);

  assert(!tablo::settings_valid_url("http://"));
  assert(!tablo::settings_valid_url("https:///path"));
  assert(!tablo::settings_valid_url("http://:2375"));
  assert(!tablo::settings_valid_url("http://@"));
  assert(!tablo::settings_valid_url("http://user@"));
  assert(!tablo::settings_valid_url("http://user@:2375"));
  assert(tablo::settings_valid_url("http://192.0.2.10:2375"));
  assert(tablo::settings_valid_url("https://example.com/path"));
  assert(!tablo::settings_valid_url("http://user:pass@192.0.2.10:2375"));

  char safe_url[96] = {};
  tablo::redact_url_for_display("http://user:pass@192.0.2.10:2375/path",
                                safe_url, sizeof(safe_url));
  assert(std::strcmp(safe_url, "http://***@192.0.2.10:2375/path") == 0);
  tablo::redact_url_for_display("http://192.0.2.10:2375/path", safe_url,
                                sizeof(safe_url));
  assert(std::strcmp(safe_url, "http://192.0.2.10:2375/path") == 0);
  tablo::redact_url_for_display("http://host/path?x=@", safe_url,
                                sizeof(safe_url));
  assert(std::strcmp(safe_url, "http://host/path?x=@") == 0);
  tablo::redact_url_for_display(
      "http://host/path?token=secret&x=1&password=p", safe_url,
      sizeof(safe_url));
  assert(std::strcmp(safe_url,
                     "http://host/path?token=***&x=1&password=***") == 0);
  tablo::redact_url_for_display(
      "http://host/path?%74oken=secret&api%5Fkey=k", safe_url,
      sizeof(safe_url));
  assert(std::strcmp(safe_url,
                     "http://host/path?%74oken=***&api%5Fkey=***") == 0);
  char tiny[4] = {};
  tablo::redact_url_for_display("http://user:pass@host", tiny, sizeof(tiny));
  assert(std::strcmp(tiny, "***") == 0);

  Settings current;
  std::strcpy(current.purifier_token,
              "0123456789abcdef0123456789abcdef");
  std::strcpy(current.docker_token, "docker-token");
  std::strcpy(current.transmission_password, "transmission-pass");
  std::strcpy(current.opencode_token, "opencode-token");

  const char* keep_secret =
      R"json({"wifi_ssid":"net","admin_user":"admin","admin_password":"strong-pass-123","purifier_enabled":true,"purifier_ip":"192.0.2.50","purifier_token":"","docker_enabled":true,"docker_url":"http://192.0.2.10:2375","docker_token":""})json";
  Settings merged;
  assert(tablo::parse_settings_json(keep_secret, std::strlen(keep_secret),
                                    merged, error, sizeof(error), &current));
  assert(std::strcmp(merged.purifier_token,
                     "0123456789abcdef0123456789abcdef") == 0);
  assert(std::strcmp(merged.docker_token, "docker-token") == 0);

  const char* absent_secret =
      R"json({"wifi_ssid":"net","admin_user":"admin","admin_password":"strong-pass-123"})json";
  Settings absent;
  assert(tablo::parse_settings_json(absent_secret, std::strlen(absent_secret),
                                    absent, error, sizeof(error), &current));
  assert(absent.purifier_token[0] == '\0');
  assert(absent.docker_token[0] == '\0');
  assert(absent.transmission_password[0] == '\0');
  assert(absent.opencode_token[0] == '\0');

  const char* selected_containers =
      R"json({"wifi_ssid":"net","admin_user":"admin","admin_password":"strong-pass-123","docker_selected":"nginx, extra"})json";
  Settings selected_out;
  assert(tablo::parse_settings_json(selected_containers,
                                    std::strlen(selected_containers),
                                    selected_out, error, sizeof(error)));
  assert(selected_out.docker_selected_count == 2);
  assert(std::strcmp(tablo::docker_selected_at(selected_out, 0), "nginx") == 0);
  assert(std::strcmp(tablo::docker_selected_at(selected_out, 1), "extra") == 0);

  const char* duplicate_selection =
      R"json({"wifi_ssid":"net","admin_user":"admin","admin_password":"strong-pass-123","docker_selected":"a,a,b"})json";
  Settings duplicate_out;
  assert(tablo::parse_settings_json(duplicate_selection,
                                    std::strlen(duplicate_selection),
                                    duplicate_out, error, sizeof(error)));
  assert(duplicate_out.docker_selected_count == 2);
  assert(std::strcmp(tablo::docker_selected_at(duplicate_out, 0), "a") == 0);
  assert(std::strcmp(tablo::docker_selected_at(duplicate_out, 1), "b") == 0);

  const char* full_with_duplicate =
      R"json({"wifi_ssid":"net","admin_user":"admin","admin_password":"strong-pass-123","docker_selected":"a,b,c,d,e,f,a"})json";
  Settings full_out;
  assert(tablo::parse_settings_json(full_with_duplicate,
                                    std::strlen(full_with_duplicate),
                                    full_out, error, sizeof(error)));
  assert(full_out.docker_selected_count == 6);
  char selected_text[64] = {};
  tablo::format_docker_selection(selected_out, selected_text,
                                 sizeof(selected_text));
  assert(std::strcmp(selected_text, "nginx, extra") == 0);

  const char* too_many_containers =
      R"json({"wifi_ssid":"net","admin_user":"admin","admin_password":"strong-pass-123","docker_selected":"a,b,c,d,e,f,g"})json";
  assert(!tablo::parse_settings_json(too_many_containers,
                                     std::strlen(too_many_containers),
                                     selected_out, error, sizeof(error)));
  assert(std::strstr(error, "docker_selected") != nullptr);

  Settings long_selection;
  long_selection.docker_selected_count = 6;
  for (int i = 0; i < 6; ++i) {
    char* slot = tablo::docker_selected_at(long_selection, i);
    std::memset(slot, 'a' + i, 31);
    slot[31] = '\0';
  }
  char long_text[224] = {};
  tablo::format_docker_selection(long_selection, long_text,
                                 sizeof(long_text));
  Settings long_roundtrip;
  assert(tablo::parse_docker_selection(long_text, long_roundtrip, error,
                                       sizeof(error)));
  assert(long_roundtrip.docker_selected_count == 6);
}

void test_schedule() {
  uint16_t minutes = 0;
  assert(tablo::parse_hhmm("18:00", minutes));
  assert(minutes == 18U * 60U);
  assert(tablo::parse_hhmm("7:05", minutes));
  assert(minutes == 7U * 60U + 5U);
  assert(!tablo::parse_hhmm("", minutes));
  assert(!tablo::parse_hhmm("24:00", minutes));
  assert(!tablo::parse_hhmm("7", minutes));
  assert(!tablo::parse_hhmm("7:60", minutes));
  assert(!tablo::parse_hhmm("xx:yy", minutes));

  char text[8];
  tablo::format_hhmm(18U * 60U, text, sizeof(text));
  assert(std::strcmp(text, "18:00") == 0);
  tablo::format_hhmm(7U * 60U + 5U, text, sizeof(text));
  assert(std::strcmp(text, "07:05") == 0);

  tablo::NightSchedule schedule;
  assert(tablo::night_schedule_valid(schedule));
  schedule.enabled = true;

  assert(tablo::display_mode_for(schedule, 7U * 60U, true) ==
         tablo::DisplayMode::Day);
  assert(tablo::display_mode_for(schedule, 17U * 60U + 59U, true) ==
         tablo::DisplayMode::Day);
  assert(tablo::display_mode_for(schedule, 18U * 60U, true) ==
         tablo::DisplayMode::Evening);
  assert(tablo::display_mode_for(schedule, 22U * 60U + 59U, true) ==
         tablo::DisplayMode::Evening);
  assert(tablo::display_mode_for(schedule, 23U * 60U, true) ==
         tablo::DisplayMode::Night);
  assert(tablo::display_mode_for(schedule, 0, true) ==
         tablo::DisplayMode::Night);
  assert(tablo::display_mode_for(schedule, 6U * 60U + 59U, true) ==
         tablo::DisplayMode::Night);
  assert(tablo::display_mode_for(schedule, 7U * 60U, true) ==
         tablo::DisplayMode::Day);
  assert(tablo::display_mode_for(schedule, 18U * 60U, false) ==
         tablo::DisplayMode::Day);

  schedule.enabled = false;
  assert(tablo::display_mode_for(schedule, 23U * 60U, true) ==
         tablo::DisplayMode::Day);
  schedule.enabled = true;
  schedule.evening_min = schedule.night_min;
  assert(!tablo::night_schedule_valid(schedule));
  assert(tablo::display_mode_for(schedule, 23U * 60U, true) ==
         tablo::DisplayMode::Day);

  assert(tablo::brightness_for_mode(80, tablo::DisplayMode::Day) == 80);
  assert(tablo::brightness_for_mode(80, tablo::DisplayMode::Evening) == 48);
  assert(tablo::brightness_for_mode(80, tablo::DisplayMode::Night) == 20);
  assert(tablo::brightness_for_mode(80, tablo::DisplayMode::Evening, 55, 22) ==
         55);
  assert(tablo::brightness_for_mode(80, tablo::DisplayMode::Night, 55, 22) ==
         22);
  assert(tablo::brightness_for_mode(80, tablo::DisplayMode::Evening, 5, 22) ==
         5);
  assert(tablo::brightness_for_mode(80, tablo::DisplayMode::Night, 55, 0) ==
         0);
  assert(tablo::brightness_for_mode(10, tablo::DisplayMode::Day) == 10);
  assert(tablo::brightness_for_mode(0, tablo::DisplayMode::Day) == 0);

  assert(tablo::clamp_brightness_percent(0) == 0);
  assert(tablo::clamp_brightness_percent(13) == 13);
  assert(tablo::clamp_brightness_percent(100) == 100);
  assert(tablo::clamp_brightness_percent(101) == 100);

  assert(tablo::brightness_to_duty_percent(0) == 0);
  assert(tablo::brightness_to_duty_percent(1) == 14);
  assert(tablo::brightness_to_duty_percent(100) == 100);
  assert(tablo::brightness_to_duty_percent(50) == 57);
  assert(tablo::brightness_to_duty_percent(0, 25) == 0);
  assert(tablo::brightness_to_duty_percent(1, 25) == 25);
  assert(tablo::brightness_to_duty_percent(50, 25) == 62);
  assert(tablo::brightness_to_duty_percent(100, 25) == 100);
  assert(tablo::brightness_to_duty_percent(1, 100) == 100);
  assert(tablo::duty_to_brightness_percent(0) == 0);
  assert(tablo::duty_to_brightness_percent(13) == 0);
  assert(tablo::duty_to_brightness_percent(14) == 1);
  assert(tablo::duty_to_brightness_percent(80) == 77);
  assert(tablo::duty_to_brightness_percent(100) == 100);
}

void test_settings_hash_and_setup() {
  const char* a = "tablo-config-a";
  const char* b = "tablo-config-b";
  assert(tablo::settings_config_hash(a, std::strlen(a)) ==
         tablo::settings_config_hash(a, std::strlen(a)));
  assert(tablo::settings_config_hash(a, std::strlen(a)) !=
         tablo::settings_config_hash(b, std::strlen(b)));

  Settings settings;
  assert(tablo::settings_need_setup(settings));
  std::strcpy(settings.wifi_ssid, "net");
  assert(tablo::settings_need_setup(settings));
  std::strcpy(settings.admin_user, "admin");
  std::strcpy(settings.admin_password, "change-me");
  assert(tablo::settings_need_setup(settings));
  std::strcpy(settings.admin_password, "short");
  assert(tablo::settings_need_setup(settings));
  std::strcpy(settings.admin_password, "strong-pass-123");
  assert(!tablo::settings_need_setup(settings));
}

}  // namespace

void test_date_format() {
  char out[32] = {};
  tablo::format_date_text(out, sizeof(out), 26, 11, 2026, 4,
                          tablo::DateFormat::DayMonthWeekday);
  assert(std::strcmp(out, "26 ноя · Чт") == 0);
  tablo::format_date_text(out, sizeof(out), 26, 11, 2026, 4,
                          tablo::DateFormat::WeekdayDayMonth);
  assert(std::strcmp(out, "Чт, 26 ноя") == 0);
  tablo::format_date_text(out, sizeof(out), 26, 11, 2026, 4,
                          tablo::DateFormat::Numeric);
  assert(std::strcmp(out, "26.11.2026") == 0);
}

void test_settings_sanitize() {
  Settings settings;
  std::memset(tablo::docker_selected_at(settings, 0), 'x',
              sizeof(settings.docker_selected[0]));
  std::memset(tablo::docker_selected_at(settings, 5), 'y',
              sizeof(settings.docker_selected_extra));
  std::memset(settings.wifi_ssid, 'x', sizeof(settings.wifi_ssid));
  std::memset(settings.admin_user, 'x', sizeof(settings.admin_user));
  std::strcpy(settings.admin_user, "ad:min");
  std::memset(settings.docker_url, 'x', sizeof(settings.docker_url));
  std::memset(settings.opencode_token, 'x', sizeof(settings.opencode_token));
  settings.docker_selected_count = 255;
  settings.rotation_interval_s = 1;
  settings.purifier_interval_s = 9999;
  settings.docker_interval_s = 0;
  settings.transmission_interval_s = 60000;
  settings.opencode_interval_s = 1;
  settings.brightness = 200;
  settings.backlight_pwm_hz = 50;
  settings.backlight_min_duty = 0;
  settings.date_format = static_cast<tablo::DateFormat>(99);
  settings.schedule.night_min = 5000;

  assert(tablo::settings_sanitize(settings));
  assert(settings.docker_selected_count == 6);
  assert_terminated(settings.docker_selected[0]);
  assert_terminated(settings.docker_selected_extra);
  assert_terminated(settings.wifi_ssid);
  assert_terminated(settings.admin_user);
  assert(settings.admin_user[0] == '\0');
  assert_terminated(settings.docker_url);
  assert_terminated(settings.opencode_token);
  assert(settings.rotation_interval_s == 10);
  assert(settings.purifier_interval_s == 3600);
  assert(settings.docker_interval_s == 30);
  assert(settings.transmission_interval_s == 600);
  assert(settings.opencode_interval_s == 30);
  assert(settings.brightness == 100);
  assert(settings.backlight_pwm_hz == 100);
  assert(settings.backlight_min_duty == 1);
  assert(settings.date_format == tablo::DateFormat::DayMonthWeekday);
  assert(!settings.schedule.enabled);
  assert(tablo::night_schedule_valid(settings.schedule));

  Settings clean;
  assert(!tablo::settings_sanitize(clean));

  Settings high_backlight;
  high_backlight.backlight_pwm_hz = 30000;
  high_backlight.backlight_min_duty = 200;
  assert(tablo::settings_sanitize(high_backlight));
  assert(high_backlight.backlight_pwm_hz == 20000);
  assert(high_backlight.backlight_min_duty == 100);

  Settings bad_bool;
  auto* raw = reinterpret_cast<unsigned char*>(&bad_bool.night_mode);
  *raw = 2;
  assert(!tablo::settings_bool_fields_valid(bad_bool));
  Settings valid_bool;
  assert(tablo::settings_bool_fields_valid(valid_bool));
}

int main() {
  test_upload_tracker();
  test_flash_guard();
  test_net_auth_core();
  test_json_paths();
  test_json_exact_lengths();
  test_json_uint64_and_elements();
  test_manifest();
  test_version_compare();
  test_weather();
  test_air();
  test_docker();
  test_transmission();
  test_opencode();
  test_state_store();
  test_miio();
  test_settings();
  test_settings_json();
  test_settings_sanitize();
  test_schedule();
  test_date_format();
  test_settings_hash_and_setup();

  std::puts("test_core: all tests passed");
  return 0;
}
