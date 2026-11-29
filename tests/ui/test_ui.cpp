#include <lvgl.h>

#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>

#include "core/platform.h"
#include "core/state_store.h"
#include "hal_wasm/mock_provider.h"
#include "ui/theme.h"
#include "ui/ui.h"

namespace tablo {
int test_platform_reboots();
int test_platform_last_action();
int test_platform_external_calls();
int test_platform_rotation_calls();
int test_platform_purifier_interval();
int test_platform_docker_calls();
int test_platform_docker_selection_calls();
int test_platform_transmission_calls();
int test_platform_opencode_calls();
int test_platform_service_refresh_calls();
}

namespace {

constexpr int kWidth = 480;
constexpr int kHeight = 480;
constexpr uint32_t kFrameMs = 16;

alignas(64) uint16_t g_framebuffer[kWidth * kHeight];
uint32_t g_tick_ms = 0;
int g_errors = 0;
int g_flush_count = 0;
lv_indev_t* g_indev = nullptr;
lv_point_t g_pointer{};
bool g_pointer_pressed = false;

uint32_t tick_cb() { return g_tick_ms; }

void pointer_read_cb(lv_indev_t*, lv_indev_data_t* data) {
  data->point = g_pointer;
  data->state =
      g_pointer_pressed ? LV_INDEV_STATE_PRESSED : LV_INDEV_STATE_RELEASED;
}

void flush_cb(lv_display_t* display, const lv_area_t* area, uint8_t* px_map) {
  if (area == nullptr || px_map == nullptr) {
    std::printf("FAIL flush: null area or pixel map\n");
    ++g_errors;
  } else if (area->x1 < 0 || area->y1 < 0 || area->x2 >= kWidth ||
             area->y2 >= kHeight || area->x1 > area->x2 ||
             area->y1 > area->y2) {
    std::printf("FAIL flush: area out of bounds (%d,%d)-(%d,%d)\n", area->x1,
                area->y1, area->x2, area->y2);
    ++g_errors;
  } else {
    ++g_flush_count;
  }
  lv_display_flush_ready(display);
}

void check(bool ok, const char* what) {
  std::printf("%s %s\n", ok ? "ok  " : "FAIL", what);
  if (!ok) {
    ++g_errors;
  }
}

void render_frames(int frames) {
  for (int i = 0; i < frames; ++i) {
    g_tick_ms += kFrameMs;
    lv_timer_handler();
  }
}

bool render_until_home_page(int page, int max_frames) {
  for (int i = 0; i < max_frames; ++i) {
    g_tick_ms += kFrameMs;
    lv_timer_handler();
    if (tablo::ui_test_current_home_page() == page) {
      return true;
    }
  }
  return tablo::ui_test_current_home_page() == page;
}

void swipe(int from_x, int to_x, int y) {
  g_pointer.x = from_x;
  g_pointer.y = y;
  g_pointer_pressed = true;
  lv_indev_read(g_indev);
  for (int step = 1; step <= 6; ++step) {
    g_pointer.x = from_x + (to_x - from_x) * step / 6;
    g_tick_ms += kFrameMs;
    lv_indev_read(g_indev);
  }
  g_pointer_pressed = false;
  lv_indev_read(g_indev);
  g_tick_ms += 400;
}

bool framebuffer_has_content() {
  size_t non_black = 0;
  for (uint16_t pixel : g_framebuffer) {
    if (pixel != 0) {
      ++non_black;
    }
  }
  return non_black > static_cast<size_t>(kWidth) * 32;
}

uint32_t framebuffer_checksum() {
  uint32_t hash = 2166136261u;
  for (uint16_t pixel : g_framebuffer) {
    hash ^= pixel;
    hash *= 16777619u;
  }
  return hash;
}

/** Optional visual artefact: set TABLO_UI_DUMP_DIR to write PPM snapshots. */
void dump_screen(const char* name) {
  const char* dir = std::getenv("TABLO_UI_DUMP_DIR");
  if (dir == nullptr || name == nullptr) {
    return;
  }
  char path[256];
  std::snprintf(path, sizeof(path), "%s/%s.ppm", dir, name);
  FILE* file = std::fopen(path, "wb");
  if (file == nullptr) {
    std::printf("WARN cannot write %s\n", path);
    return;
  }
  std::fprintf(file, "P6\n%d %d\n255\n", kWidth, kHeight);
  for (int y = 0; y < kHeight; ++y) {
    for (int x = 0; x < kWidth; ++x) {
      const uint16_t pixel = g_framebuffer[y * kWidth + x];
      const uint8_t rgb[3] = {
          static_cast<uint8_t>(((pixel >> 11) & 0x1F) * 255 / 31),
          static_cast<uint8_t>(((pixel >> 5) & 0x3F) * 255 / 63),
          static_cast<uint8_t>((pixel & 0x1F) * 255 / 31)};
      std::fwrite(rgb, 1, sizeof(rgb), file);
    }
  }
  std::fclose(file);
  std::printf("dump %s\n", path);
}

bool starts_with(const char* text, const char* prefix) {
  return std::strncmp(text, prefix, std::strlen(prefix)) == 0;
}

}  // namespace

int main() {
  std::printf("UI smoke test: mock=%s\n", TABLO_MOCK_DATA_PATH);

  tablo::mock_provider().begin(TABLO_MOCK_DATA_PATH);
  check(tablo::mock_provider().loaded(), "mock_data.json loaded");
  check(tablo::mock_provider().state().weather.condition[0] != '\0',
        "mock_provider state populated");

  tablo::AppState state = tablo::g_state.snapshot();
  check(std::strcmp(state.fw_version, TABLO_EXPECTED_VERSION) == 0,
        "fw_version from VERSION");
  check(state.weather.valid, "weather valid");
  check(state.weather.humidity == 64 && state.weather.wind_ms == 3,
        "weather humidity/wind from mock");
  check(state.weather.updated_uptime_s == 3715,
        "weather updated_uptime_s from mock");
  check(state.wifi_connected && std::strcmp(state.ip, "192.0.2.42") == 0,
        "wifi/ip from mock");
  check(std::strcmp(state.pings[tablo::kPingVps].label, "VPS") == 0,
        "VPS ping label from mock");
  check(state.external.valid && state.external.pm25 == 8,
        "purifier data from mock");
  check(state.docker.valid && state.docker.count == 5 &&
            state.docker.cpu_pct == 18 && state.docker.ram_pct == 41,
        "docker containers/resources from mock");
  check(std::strcmp(state.docker.containers[0].name, "nextcloud") == 0 &&
            std::strcmp(state.docker.containers[4].name, "vaultwarden") == 0,
        "docker container names from mock");
  check(state.docker.interval_s == 60, "docker interval from mock");
  check(state.transmission.valid && state.transmission.down_bps == 4200000 &&
            std::strcmp(state.transmission.torrent_name,
                        "ubuntu-24.04.iso") == 0,
        "transmission data from mock");
  check(state.transmission.downloaded_bytes == 1200000000ULL &&
            state.transmission.total_bytes == 1800000000ULL,
        "transmission progress bytes from mock");
  check(state.transmission.interval_s == 15,
        "transmission interval from mock");
  check(state.opencode.valid &&
            std::strcmp(state.opencode.overall, "operational") == 0 &&
            std::strcmp(state.opencode.components[0], "operational") == 0 &&
            std::strcmp(state.opencode.components[1], "operational") == 0 &&
            state.opencode.usage[0].valid &&
            state.opencode.usage[0].remaining_pct == 60 &&
            state.opencode.usage[1].remaining_pct == 25 &&
            state.opencode.usage[2].remaining_pct == 10,
        "opencode status data from mock");
  check(state.opencode.interval_s == 60, "opencode interval from mock");
  check(state.purifier_interval_s == 300, "purifier interval from mock");
  check(state.rotation_enabled && state.rotation_interval_s == 30,
        "rotation settings from mock");
  check(starts_with(state.docker.url, "http://192.0.2."),
        "docker URL uses TEST-NET");

  lv_init();
  lv_tick_set_cb(tick_cb);

  lv_display_t* display = lv_display_create(kWidth, kHeight);
  check(display != nullptr, "lv_display_create");
  if (display == nullptr) {
    return 1;
  }
  lv_display_set_color_format(display, LV_COLOR_FORMAT_RGB565);
  lv_display_set_flush_cb(display, flush_cb);
  lv_display_set_buffers(display, g_framebuffer, nullptr, sizeof(g_framebuffer),
                         LV_DISPLAY_RENDER_MODE_DIRECT);
  lv_display_set_default(display);

  g_indev = lv_indev_create();
  check(g_indev != nullptr, "lv_indev_create");
  lv_indev_set_type(g_indev, LV_INDEV_TYPE_POINTER);
  lv_indev_set_read_cb(g_indev, pointer_read_cb);
  lv_indev_set_display(g_indev, display);
  lv_indev_set_mode(g_indev, LV_INDEV_MODE_EVENT);

  tablo::ui_init();
  check(lv_screen_active() != nullptr, "ui_init created a screen");
  tablo::ui_update(state);

  /* ---------------------------------------------------------- dashboard 01 */
  render_frames(40);
  check(g_flush_count > 0, "dashboard flushed at least once");
  check(framebuffer_has_content(), "dashboard rendered visible pixels");
  dump_screen("dashboard-01");
  const uint32_t dashboard_hash = framebuffer_checksum();
  lv_obj_t* dashboard = lv_screen_active();
  check(tablo::ui_test_current_home_page() == 0, "home page 0 is active");

  /* --------------------------------------------------------------- swipes */
  swipe(420, 80, 300);
  check(tablo::ui_test_current_home_page() == 1,
        "swipe left on page 01 opens page 02");
  swipe(420, 80, 300);
  check(tablo::ui_test_current_home_page() == 1,
        "swipe left on page 02 does not wrap to page 01");
  swipe(80, 420, 300);
  check(tablo::ui_test_current_home_page() == 0,
        "swipe right on page 02 returns to page 01");
  swipe(80, 420, 300);
  check(tablo::ui_test_current_home_page() == 0,
        "swipe right on page 01 does not wrap to page 02");

  /* ---------------------------------------------------------- dashboard 02 */
  tablo::ui_test_show_dashboard_page(1);
  tablo::ui_update(state);
  render_frames(40);
  check(lv_screen_active() != dashboard, "network dashboard loaded");
  check(tablo::ui_test_current_home_page() == 1, "home page 1 is active");
  check(framebuffer_has_content(), "network dashboard rendered pixels");
  dump_screen("dashboard-02");
  const uint32_t network_day_hash = framebuffer_checksum();
  check(network_day_hash != dashboard_hash,
        "network dashboard changed the framebuffer");

  tablo::ui_test_show_settings();
  render_frames(10);
  check(lv_screen_active() != dashboard, "settings opened from page 02");
  tablo::ui_test_go_home();
  render_frames(10);
  check(tablo::ui_test_current_home_page() == 1 &&
            lv_screen_active() != dashboard,
        "home returns to the last dashboard page");

  state.night_mode = true;
  state.display_mode = tablo::DisplayMode::Night;
  tablo::g_state.set(state);
  tablo::ui_update(state);
  render_frames(30);
  check(framebuffer_has_content(), "network dashboard night theme rendered");
  dump_screen("dashboard-02-night");
  check(framebuffer_checksum() != network_day_hash,
        "night theme changed the network dashboard");
  state.night_mode = false;
  state.display_mode = tablo::DisplayMode::Day;
  tablo::g_state.set(state);
  tablo::ui_update(state);
  render_frames(20);

  /* -------------------------------------------------------------- rotation */
  state.rotation_enabled = true;
  state.rotation_interval_s = 1;
  tablo::g_state.set(state);
  tablo::ui_update(state);
  tablo::ui_test_show_dashboard_page(0);
  check(render_until_home_page(1, 140),
        "rotation switched 01 -> 02 after one second");

  tablo::ui_test_show_dashboard_page(1);
  check(render_until_home_page(0, 140),
        "rotation switched 02 -> 01 after one second");

  state.rotation_enabled = false;
  state.rotation_interval_s = 30;
  tablo::g_state.set(state);
  tablo::ui_update(state);
  tablo::ui_test_show_dashboard_page(0);
  render_frames(80);
  check(tablo::ui_test_current_home_page() == 0,
        "disabled rotation does not switch pages");

  tablo::ui_test_tick_rotation();
  check(tablo::ui_test_current_home_page() == 0,
        "forced rotation ticks keep disabled rotation off");

  /* --------------------------------------------------------------- settings */
  tablo::ui_test_show_settings();
  tablo::ui_update(state);
  render_frames(40);
  check(lv_screen_active() != dashboard, "settings screen loaded");
  check(framebuffer_checksum() != dashboard_hash,
        "settings screen changed the framebuffer");
  check(framebuffer_has_content(), "settings screen rendered visible pixels");
  dump_screen("settings");
  const uint32_t settings_hash = framebuffer_checksum();

  /* A static settings screen must not be invalidated by periodic ui_update()
   * calls. Flushes here are what the panel shows as flicker. */
  const int settings_flushes = g_flush_count;
  for (int i = 0; i < 8; ++i) {
    tablo::ui_update(state);
    render_frames(8);
  }
  check(g_flush_count == settings_flushes,
        "idle settings screen does not keep redrawing");

  state.schedule.enabled = true;
  state.schedule.evening_min = 18U * 60U;
  state.schedule.night_min = 23U * 60U;
  state.schedule.day_min = 7U * 60U;
  state.display_mode = tablo::DisplayMode::Evening;
  tablo::g_state.set(state);
  tablo::ui_test_show_schedule();
  tablo::ui_update(state);
  render_frames(30);
  check(lv_screen_active() != dashboard, "schedule screen loaded");
  check(framebuffer_has_content(), "schedule screen rendered visible pixels");
  check(framebuffer_checksum() != settings_hash,
        "schedule screen changed the framebuffer");
  state.display_mode = tablo::DisplayMode::Day;
  state.schedule.enabled = false;
  tablo::g_state.set(state);

  state.brightness = 80;
  state.evening_brightness = 48;
  state.night_brightness = 20;
  tablo::g_state.set(state);
  tablo::ui_test_show_brightness();
  tablo::ui_update(state);
  render_frames(30);
  check(lv_screen_active() != dashboard, "brightness screen loaded");
  check(framebuffer_has_content(),
        "brightness screen rendered visible pixels");
  dump_screen("brightness");
  check(framebuffer_checksum() != settings_hash,
        "brightness screen changed the framebuffer");
  tablo::ui_test_set_mode_brightness(2, 26);
  render_frames(5);
  check(tablo::g_state.snapshot().night_brightness == 26,
        "night brightness slider saved");
  state = tablo::g_state.snapshot();
  tablo::ui_update(state);
  tablo::ui_test_set_mode_brightness(1, -5);
  render_frames(5);
  check(tablo::g_state.snapshot().evening_brightness == 0,
        "evening brightness clamps to zero percent");
  state = tablo::g_state.snapshot();

  /* ---------------------------------------------------------------- options */
  tablo::ui_test_show_options();
  tablo::ui_update(state);
  render_frames(30);
  check(lv_screen_active() != dashboard, "options screen loaded");
  check(framebuffer_has_content(), "options screen rendered visible pixels");
  const uint32_t options_hash = framebuffer_checksum();
  check(options_hash != settings_hash, "options screen changed the framebuffer");

  tablo::ui_test_open_rotation_modal();
  render_frames(10);
  check(tablo::ui_test_rotation_modal_visible(), "rotation modal shown");
  check(framebuffer_has_content(), "rotation modal rendered");
  tablo::ui_test_rotation_set_enabled(false);
  tablo::ui_test_rotation_select(3);
  tablo::ui_test_rotation_save();
  render_frames(10);
  check(!tablo::ui_test_rotation_modal_visible(), "rotation modal saved");
  check(tablo::test_platform_rotation_calls() >= 1,
        "rotation platform setter called");
  state = tablo::g_state.snapshot();
  check(!state.rotation_enabled && state.rotation_interval_s == 60,
        "rotation modal stored disabled/60s");

  tablo::ui_test_open_rotation_modal();
  render_frames(5);
  check(tablo::ui_test_rotation_modal_visible(),
        "rotation modal reopened");
  tablo::ui_test_rotation_set_enabled(true);
  tablo::ui_test_rotation_select(2);
  tablo::ui_test_rotation_save();
  render_frames(5);
  state = tablo::g_state.snapshot();
  check(state.rotation_enabled && state.rotation_interval_s == 30,
        "rotation modal stored enabled/30s");

  tablo::platform().setRotation(true, 45);
  tablo::ui_update(tablo::g_state.snapshot());
  tablo::ui_test_open_rotation_modal();
  render_frames(5);
  tablo::ui_test_rotation_save();
  render_frames(5);
  check(tablo::g_state.snapshot().rotation_interval_s == 45,
        "custom rotation interval preserved");

  tablo::ui_update(state);
  render_frames(10);
  check(framebuffer_has_content(), "options screen updated after rotation");

  /* --------------------------------------------------------- system screen */
  tablo::ui_test_show_system();
  tablo::ui_update(state);
  render_frames(30);
  check(lv_screen_active() != dashboard, "system screen loaded");
  check(framebuffer_has_content(), "system screen rendered visible pixels");

  /* ------------------------------------------------------- external services */
  tablo::ui_test_show_external();
  tablo::ui_update(state);
  render_frames(30);
  check(lv_screen_active() != dashboard, "external service list loaded");
  check(framebuffer_has_content(), "external service list rendered pixels");
  dump_screen("external-list");
  const uint32_t external_hash = framebuffer_checksum();
  check(external_hash != options_hash,
        "external service list changed the framebuffer");
  const int external_flushes = g_flush_count;
  for (int i = 0; i < 8; ++i) {
    tablo::ui_update(state);
    render_frames(8);
  }
  check(g_flush_count == external_flushes,
        "idle external list does not keep redrawing");

  tablo::ui_test_open_external_service(0);
  tablo::ui_update(tablo::g_state.snapshot());
  render_frames(30);
  check(lv_screen_active() != dashboard, "purifier sub-screen loaded");
  check(framebuffer_has_content(), "purifier sub-screen rendered pixels");
  dump_screen("service-purifier");

  tablo::ui_test_edit_external_ip();
  render_frames(10);
  check(tablo::ui_test_external_modal_visible(), "external IP modal shown");
  tablo::ui_test_set_external_text("192.0.2.60");
  tablo::ui_test_save_external();
  render_frames(10);
  check(!tablo::ui_test_external_modal_visible(),
        "external IP modal saved and closed");
  check(std::strcmp(tablo::g_state.snapshot().external.ip, "192.0.2.60") == 0,
        "external IP saved");

  tablo::ui_test_edit_external_token();
  render_frames(10);
  check(tablo::ui_test_external_modal_visible(), "external token modal shown");
  tablo::ui_test_set_external_text("bad-token");
  tablo::ui_test_save_external();
  render_frames(5);
  check(tablo::ui_test_external_modal_visible(),
        "invalid token keeps the modal open");
  tablo::ui_test_set_external_text("0123456789abcdef0123456789abcdef");
  tablo::ui_test_save_external();
  render_frames(10);
  check(!tablo::ui_test_external_modal_visible(),
        "valid token closes the modal");
  check(tablo::g_state.snapshot().external.token_set,
        "external token saved");
  check(tablo::test_platform_external_calls() >= 2,
        "external platform setter called");

  tablo::ui_test_open_external_interval();
  render_frames(10);
  check(tablo::ui_test_external_interval_visible(),
        "purifier interval modal shown");
  tablo::ui_test_external_interval_select(4);
  tablo::ui_test_external_interval_save();
  render_frames(10);
  check(!tablo::ui_test_external_interval_visible(),
        "purifier interval modal saved");
  check(tablo::test_platform_purifier_interval() == 3600,
        "purifier interval setter called");
  check(tablo::g_state.snapshot().purifier_interval_s == 3600,
        "purifier interval stored");

  tablo::platform().setPurifierInterval(123);
  tablo::ui_update(tablo::g_state.snapshot());
  tablo::ui_test_open_external_interval();
  render_frames(5);
  tablo::ui_test_external_interval_save();
  render_frames(5);
  check(tablo::test_platform_purifier_interval() == 123,
        "custom purifier interval preserved");
  tablo::ui_update(tablo::g_state.snapshot());
  render_frames(10);
  check(framebuffer_has_content(), "purifier screen updated after edits");

  /* ------------------------------------------------------- docker sub-screen */
  tablo::ui_test_show_external();
  tablo::ui_update(tablo::g_state.snapshot());
  render_frames(10);
  tablo::ui_test_open_external_service(1);
  tablo::ui_update(tablo::g_state.snapshot());
  render_frames(30);
  check(lv_screen_active() != dashboard, "docker sub-screen loaded");
  check(framebuffer_has_content(), "docker sub-screen rendered pixels");
  dump_screen("service-docker");

  tablo::ui_test_service_edit_field(0);
  render_frames(5);
  check(tablo::ui_test_service_modal_visible(), "docker URL modal shown");
  tablo::ui_test_service_set_text("ftp://192.0.2.10");
  tablo::ui_test_service_save();
  render_frames(5);
  check(tablo::ui_test_service_modal_visible(),
        "invalid docker URL keeps modal open");
  tablo::ui_test_service_set_text("http://192.0.2.10:2375");
  tablo::ui_test_service_save();
  render_frames(10);
  check(!tablo::ui_test_service_modal_visible(),
        "valid docker URL closes modal");
  check(std::strcmp(tablo::g_state.snapshot().docker.url,
                    "http://192.0.2.10:2375") == 0,
        "docker URL saved");

  tablo::ui_test_service_edit_field(2);
  render_frames(5);
  check(tablo::ui_test_service_modal_visible(), "docker token modal shown");
  tablo::ui_test_service_set_text("");
  tablo::ui_test_service_save();
  render_frames(5);
  check(!tablo::ui_test_service_modal_visible(),
        "empty docker token keeps current token");
  tablo::ui_test_service_edit_field(2);
  render_frames(5);
  tablo::ui_test_service_set_text("docker-test-token");
  tablo::ui_test_service_save();
  render_frames(10);
  check(tablo::g_state.snapshot().docker.token_set,
        "docker token saved");

  tablo::ui_test_service_open_interval();
  render_frames(5);
  check(tablo::ui_test_service_interval_visible(),
        "docker interval modal shown");
  tablo::ui_test_service_interval_select(3);
  tablo::ui_test_service_interval_save();
  render_frames(10);
  check(tablo::g_state.snapshot().docker.interval_s == 600,
        "docker interval saved");
  check(tablo::test_platform_docker_calls() >= 3,
        "docker platform setter called");

  tablo::ui_test_service_check();
  render_frames(5);
  check(tablo::test_platform_service_refresh_calls() >= 1,
        "service check button requests a refresh");

  tablo::ui_test_service_open_containers();
  render_frames(10);
  check(tablo::ui_test_service_containers_visible(),
        "docker containers modal shown");
  check(framebuffer_has_content(), "docker containers modal rendered");
  dump_screen("docker-containers-modal");
  tablo::ui_test_service_container_toggle(0);
  tablo::ui_test_service_container_toggle(1);
  tablo::ui_test_service_containers_save();
  render_frames(10);
  check(!tablo::ui_test_service_containers_visible(),
        "docker containers modal saved");
  check(tablo::test_platform_docker_selection_calls() >= 1,
        "docker selection platform setter called");
  check(tablo::g_state.snapshot().docker.selected_count == 2,
        "docker selection stored");
  check(tablo::g_state.snapshot().docker.count == 2,
        "docker dashboard filtered to selection");
  tablo::ui_test_show_dashboard_page(1);
  tablo::ui_update(tablo::g_state.snapshot());
  render_frames(20);
  check(framebuffer_has_content(), "filtered docker dashboard rendered");
  dump_screen("dashboard-02-docker-filtered");

  /* ------------------------------------------------- transmission sub-screen */
  tablo::ui_test_show_external();
  tablo::ui_update(tablo::g_state.snapshot());
  render_frames(10);
  tablo::ui_test_open_external_service(2);
  tablo::ui_update(tablo::g_state.snapshot());
  render_frames(30);
  check(lv_screen_active() != dashboard, "transmission sub-screen loaded");
  check(framebuffer_has_content(),
        "transmission sub-screen rendered pixels");
  dump_screen("service-transmission");

  tablo::ui_test_service_edit_field(0);
  render_frames(5);
  tablo::ui_test_service_set_text("http://192.0.2.11:9091/transmission/rpc");
  tablo::ui_test_service_save();
  render_frames(10);
  check(std::strcmp(tablo::g_state.snapshot().transmission.url,
                    "http://192.0.2.11:9091/transmission/rpc") == 0,
        "transmission URL saved");

  tablo::ui_test_service_edit_field(1);
  render_frames(5);
  tablo::ui_test_service_set_text("tablo");
  tablo::ui_test_service_save();
  render_frames(10);
  check(std::strcmp(tablo::g_state.snapshot().transmission.user, "tablo") == 0,
        "transmission user saved");

  tablo::ui_test_service_edit_field(2);
  render_frames(5);
  check(tablo::ui_test_service_modal_visible(),
        "transmission password modal shown");
  tablo::ui_test_service_set_text("preview-password");
  tablo::ui_test_service_save();
  render_frames(10);
  check(tablo::g_state.snapshot().transmission.password_set,
        "transmission password saved");

  tablo::ui_test_service_toggle(false);
  tablo::ui_update(tablo::g_state.snapshot());
  render_frames(5);
  check(!tablo::g_state.snapshot().transmission.enabled,
        "transmission disabled from switch");
  tablo::ui_test_service_toggle(true);
  tablo::ui_update(tablo::g_state.snapshot());
  render_frames(10);
  check(tablo::g_state.snapshot().transmission.enabled,
        "transmission re-enabled from switch");
  check(tablo::test_platform_transmission_calls() >= 4,
        "transmission platform setter called");

  /* ---------------------------------------------------- opencode sub-screen */
  tablo::ui_test_show_external();
  tablo::ui_update(tablo::g_state.snapshot());
  render_frames(10);
  tablo::ui_test_open_external_service(3);
  tablo::ui_update(tablo::g_state.snapshot());
  render_frames(30);
  check(lv_screen_active() != dashboard, "opencode sub-screen loaded");
  check(framebuffer_has_content(), "opencode sub-screen rendered pixels");
  dump_screen("service-opencode");

  tablo::ui_test_service_edit_field(0);
  render_frames(5);
  tablo::ui_test_service_set_text("http://192.0.2.13:8099/status");
  tablo::ui_test_service_save();
  render_frames(10);
  check(std::strcmp(tablo::g_state.snapshot().opencode.url,
                    "http://192.0.2.13:8099/status") == 0,
        "opencode URL saved");

  tablo::ui_test_service_edit_field(2);
  render_frames(5);
  tablo::ui_test_service_set_text("opencode-test-token");
  tablo::ui_test_service_save();
  render_frames(10);
  check(tablo::g_state.snapshot().opencode.token_set,
        "opencode token saved");
  check(tablo::test_platform_opencode_calls() >= 2,
        "opencode platform setter called");

  /* --------------------------------------------------------------- wifi */
  tablo::ui_test_show_wifi();
  tablo::ui_update(tablo::g_state.snapshot());
  render_frames(40);
  check(lv_screen_active() != dashboard, "wifi screen loaded");
  check(framebuffer_has_content(), "wifi screen rendered visible pixels");
  check(framebuffer_checksum() != options_hash,
        "wifi screen changed the framebuffer");

  tablo::ui_test_click_wifi_connect();
  render_frames(40);
  check(tablo::ui_test_wifi_password_visible(), "wifi password modal shown");
  check(framebuffer_has_content(), "wifi password modal rendered");
  tablo::ui_test_dismiss_wifi_password();
  render_frames(10);
  check(!tablo::ui_test_wifi_password_visible(),
        "wifi password modal dismissed");

  /* ---------------------------------------------------------------- OTA */
  tablo::ui_test_show_settings();
  tablo::ui_update(tablo::g_state.snapshot());
  render_frames(10);

  tablo::ui_test_show_update_modal(TABLO_EXPECTED_VERSION,
                                   "Доступна новая прошивка");
  tablo::ui_update(tablo::g_state.snapshot());
  render_frames(40);
  check(tablo::ui_test_update_modal_visible(), "OTA modal is visible");
  check(framebuffer_checksum() != settings_hash,
        "OTA modal changed the framebuffer");

  state = tablo::g_state.snapshot();
  state.ota.available = true;
  state.ota.downloading = true;
  state.ota.progress = 42;
  std::snprintf(state.ota.version, sizeof(state.ota.version), "%s",
                TABLO_EXPECTED_VERSION);
  std::snprintf(state.ota.status, sizeof(state.ota.status),
                "Загрузка обновления: 42%%");
  tablo::g_state.set(state);
  tablo::ui_update(state);
  render_frames(20);
  check(tablo::ui_test_update_modal_visible(), "OTA modal survives progress");
  tablo::ui_test_show_dashboard();
  tablo::ui_update(state);
  render_frames(10);
  check(tablo::ui_test_version_highlighted(),
        "version is highlighted while OTA is active");

  state.ota.available = false;
  state.ota.downloading = false;
  state.ota.progress = 100;
  std::snprintf(state.fw_version, sizeof(state.fw_version), "%s",
                TABLO_EXPECTED_VERSION);
  std::snprintf(state.ota.status, sizeof(state.ota.status),
                "Установлено %s", TABLO_EXPECTED_VERSION);
  tablo::g_state.set(state);
  tablo::ui_update(state);
  render_frames(20);
  check(tablo::ui_test_update_modal_visible(), "OTA modal shows completion");
  check(!tablo::ui_test_version_highlighted(),
        "version highlight clears when OTA is inactive");

  state.night_mode = true;
  state.display_mode = tablo::DisplayMode::Night;
  tablo::g_state.set(state);
  tablo::ui_update(state);
  render_frames(20);
  check(framebuffer_has_content(), "night theme rendered");

  state.night_mode = false;
  state.display_mode = tablo::DisplayMode::Day;
  tablo::g_state.set(state);
  tablo::ui_update(state);
  render_frames(10);

  tablo::ui_test_hide_update_modal();
  tablo::ui_update(state);
  render_frames(10);
  check(!tablo::ui_test_update_modal_visible(), "OTA modal hidden");

  tablo::ui_test_show_dashboard();
  tablo::ui_update(state);
  render_frames(20);
  check(lv_screen_active() == dashboard, "dashboard restored");

  tablo::ui_test_click_dashboard_menu();
  render_frames(40);
  check(lv_screen_active() != dashboard, "dashboard menu opens settings");
  tablo::ui_test_show_dashboard();
  tablo::ui_update(state);
  render_frames(10);

  /* --------------------------------------------------------------- setup */
  state.setup.active = true;
  state.setup.mode = tablo::SetupMode::Choice;
  std::snprintf(state.setup.status, sizeof(state.setup.status),
                "Вставьте microSD или настройте Wi-Fi");
  tablo::g_state.set(state);
  tablo::ui_test_show_setup();
  tablo::ui_update(state);
  render_frames(30);
  check(lv_screen_active() != dashboard, "setup screen loaded");
  check(framebuffer_has_content(), "setup screen rendered visible pixels");
  const uint32_t setup_hash = framebuffer_checksum();

  tablo::ui_test_click_setup_wifi();
  check(tablo::test_platform_last_action() ==
            static_cast<int>(tablo::PlatformAction::SetupChooseWifi),
        "setup Wi-Fi button reports an action");
  tablo::ui_test_click_setup_sd();
  check(tablo::test_platform_last_action() ==
            static_cast<int>(tablo::PlatformAction::SetupChooseSd),
        "setup microSD button reports an action");

  state.setup.mode = tablo::SetupMode::Sd;
  state.setup.card_mounted = true;
  std::snprintf(state.setup.status, sizeof(state.setup.status),
                "Шаблон tablo-config.example.json готов");
  tablo::g_state.set(state);
  tablo::ui_update(state);
  render_frames(30);
  check(framebuffer_checksum() != setup_hash,
        "setup SD mode changed the framebuffer");

  state.setup.active = false;
  state.setup.mode = tablo::SetupMode::None;
  state.sd_import.pending = true;
  state.sd_import.invalid = false;
  state.sd_import.event_id = 101;
  std::snprintf(state.sd_import.file, sizeof(state.sd_import.file),
                "tablo-config.json");
  tablo::g_state.set(state);
  tablo::ui_test_show_dashboard();
  tablo::ui_update(state);
  render_frames(30);
  check(tablo::ui_test_sd_import_modal_visible(), "SD import modal shown");
  check(framebuffer_has_content(), "SD import modal rendered");

  state.sd_import.pending = false;
  tablo::g_state.set(state);
  tablo::ui_update(state);
  render_frames(10);
  check(!tablo::ui_test_sd_import_modal_visible(), "SD import modal hidden");

  state.sd_import.invalid = true;
  state.sd_import.event_id = 102;
  std::snprintf(state.sd_import.error, sizeof(state.sd_import.error),
                "admin_password: минимум 8 символов");
  tablo::g_state.set(state);
  tablo::ui_update(state);
  render_frames(20);
  check(tablo::ui_test_sd_import_modal_visible(),
        "invalid SD config modal shown");

  state.sd_import.invalid = false;
  tablo::g_state.set(state);
  tablo::ui_update(state);
  render_frames(10);
  check(!tablo::ui_test_sd_import_modal_visible(),
        "invalid SD config modal hidden");

  tablo::platform().requestAction(tablo::PlatformAction::SetupChooseSd);
  check(tablo::test_platform_last_action() ==
            static_cast<int>(tablo::PlatformAction::SetupChooseSd),
        "platform::requestAction reaches test HAL");

  tablo::platform().setBrightness(55);
  check(tablo::g_state.snapshot().brightness == 55,
        "platform::setBrightness updates state");
  tablo::platform().setNightMode(true);
  check(tablo::g_state.snapshot().night_mode,
        "platform::setNightMode updates state");
  tablo::platform().checkForUpdates();
  check(tablo::g_state.snapshot().ota.checked,
        "platform::checkForUpdates updates state");
  tablo::platform().installUpdate();
  check(tablo::g_state.snapshot().ota.downloading,
        "platform::installUpdate updates state");
  tablo::platform().reboot();
  check(tablo::test_platform_reboots() == 1,
        "platform::reboot reached test HAL");

  /* -------------------------------------------- local theme colour repaint */
  const tablo::DisplayMode saved_mode = tablo::ui::theme().mode;
  lv_obj_t* probe_screen = lv_obj_create(nullptr);
  tablo::ui::theme_register_screen(probe_screen);
  lv_obj_t* probe = lv_obj_create(probe_screen);
  lv_obj_set_style_text_color(probe, tablo::ui::palette().accent, 0);
  lv_obj_t* overlay = lv_obj_create(probe_screen);
  lv_obj_set_style_bg_color(overlay, lv_color_black(), 0);

  tablo::ui::theme_apply(tablo::DisplayMode::Night);
  check(lv_color_eq(lv_obj_get_style_text_color(probe, 0),
                    tablo::ui::palette().accent),
        "local accent colour follows Night theme");
  check(lv_color_eq(lv_obj_get_style_bg_color(overlay, 0), lv_color_black()),
        "black overlay stays black after theme switch");

  tablo::ui::theme_apply(tablo::DisplayMode::Evening);
  check(lv_color_eq(lv_obj_get_style_text_color(probe, 0),
                    tablo::ui::palette().accent),
        "local accent colour follows Evening theme");
  lv_obj_delete(probe_screen);
  tablo::ui::theme_apply(saved_mode);

  check(g_errors == 0, "no UI errors");
  std::printf("UI smoke test: %s (%d flushes)\n",
              g_errors == 0 ? "OK" : "FAILED", g_flush_count);
  return g_errors == 0 ? 0 : 1;
}
