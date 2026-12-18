#include <lvgl.h>

#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <vector>

#include "core/platform.h"
#include "core/state_store.h"
#include "hal_wasm/mock_provider.h"
#include "ui/theme.h"
#include "ui/ui_theme.h"
#include "ui/ui.h"
#include "ui/widgets.h"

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

void layout_fail(const char* context, const char* what) {
  std::printf("FAIL layout [%s]: %s\n", context, what);
  ++g_errors;
}

bool areas_overlap(const lv_area_t& a, const lv_area_t& b) {
  return a.x1 <= b.x2 && a.x2 >= b.x1 && a.y1 <= b.y2 && a.y2 >= b.y1;
}

void validate_layout_tree(lv_obj_t* obj, lv_obj_t* parent, const char* context,
                          bool check_self) {
  if (obj == nullptr || lv_obj_has_flag(obj, LV_OBJ_FLAG_HIDDEN)) return;
  /* LVGL rollers keep an internally clipped option label larger than the
   * wheel; it is widget internals, not a layout box. */
  if (parent != nullptr && lv_obj_check_type(parent, &lv_roller_class)) return;

  lv_area_t area{};
  lv_obj_get_coords(obj, &area);
  if (check_self) {
    if (area.x1 < 0 || area.y1 < 0 || area.x2 >= kWidth ||
        area.y2 >= kHeight) {
      char msg[160];
      std::snprintf(msg, sizeof(msg),
                    "object out of screen (%d,%d)-(%d,%d)", area.x1, area.y1,
                    area.x2, area.y2);
      layout_fail(context, msg);
    }
    const bool full_screen =
        lv_area_get_width(&area) >= kWidth &&
        lv_area_get_height(&area) >= kHeight;
    if (!full_screen &&
        lv_area_get_width(&area) > tablo::ui::UI_CONTENT_W) {
      char msg[160];
      std::snprintf(msg, sizeof(msg),
                    "object width %d exceeds content width %d",
                    lv_area_get_width(&area), tablo::ui::UI_CONTENT_W);
      layout_fail(context, msg);
    }
    if (parent != nullptr &&
        !lv_obj_has_flag(parent, LV_OBJ_FLAG_SCROLLABLE)) {
      lv_area_t inner{};
      lv_obj_get_content_coords(parent, &inner);
      if (area.x1 < inner.x1 || area.y1 < inner.y1 ||
          area.x2 > inner.x2 || area.y2 > inner.y2) {
        char msg[200];
        std::snprintf(msg, sizeof(msg),
                      "object (%d,%d)-(%d,%d) exceeds parent inner "
                      "(%d,%d)-(%d,%d)",
                      area.x1, area.y1, area.x2, area.y2, inner.x1, inner.y1,
                      inner.x2, inner.y2);
        layout_fail(context, msg);
      }
    }
    if (lv_obj_check_type(obj, &lv_label_class)) {
      const char* text = lv_label_get_text(obj);
      if (text != nullptr && text[0] != '\0') {
        if (lv_area_get_width(&area) <= 0 ||
            lv_area_get_height(&area) <= 0) {
          layout_fail(context, "visible label with text has zero size");
        }
        const int32_t inner_h =
            lv_area_get_height(&area) -
            lv_obj_get_style_pad_top(obj, LV_PART_MAIN) -
            lv_obj_get_style_pad_bottom(obj, LV_PART_MAIN);
        const lv_font_t* font =
            lv_obj_get_style_text_font(obj, LV_PART_MAIN);
        if (font != nullptr) {
          const int32_t line_h = lv_font_get_line_height(font);
          if (inner_h < line_h) {
            char msg[200];
            std::snprintf(msg, sizeof(msg),
                          "label inner height %d smaller than font line "
                          "height %d",
                          inner_h, line_h);
            layout_fail(context, msg);
          }
        }
        const lv_label_long_mode_t long_mode = lv_label_get_long_mode(obj);
        const int32_t height_style =
            lv_obj_get_style_height(obj, LV_PART_MAIN);
        if (long_mode == LV_LABEL_LONG_MODE_WRAP ||
            height_style == LV_SIZE_CONTENT) {
          const int32_t self_h = lv_obj_get_self_height(obj);
          if (inner_h < self_h) {
            char msg[200];
            std::snprintf(msg, sizeof(msg),
                          "label inner height %d smaller than self height %d",
                          inner_h, self_h);
            layout_fail(context, msg);
          }
        }
      }
    }
    if (lv_obj_has_flag(obj, LV_OBJ_FLAG_CLICKABLE)) {
      /* Effective hit area (coords plus ext click padding) is the touch
       * target used by LVGL. */
      lv_area_t click{};
      lv_obj_get_click_area(obj, &click);
      if (!full_screen &&
          (lv_area_get_width(&click) < tablo::ui::UI_TOUCH_MIN ||
           lv_area_get_height(&click) < tablo::ui::UI_TOUCH_MIN)) {
        char msg[200];
        std::snprintf(msg, sizeof(msg),
                      "clickable target %dx%d smaller than %d px",
                      lv_area_get_width(&click), lv_area_get_height(&click),
                      tablo::ui::UI_TOUCH_MIN);
        layout_fail(context, msg);
      }
    }
  }

  const uint32_t count = lv_obj_get_child_count(obj);
  std::vector<lv_area_t> prev_areas;
  const bool is_flex =
      lv_obj_get_style_layout(obj, LV_PART_MAIN) == LV_LAYOUT_FLEX;
  for (uint32_t i = 0; i < count; ++i) {
    lv_obj_t* child = lv_obj_get_child(obj, i);
    if (child == nullptr || lv_obj_has_flag(child, LV_OBJ_FLAG_HIDDEN)) {
      continue;
    }
    validate_layout_tree(child, obj, context, true);
    lv_area_t c{};
    lv_obj_get_coords(child, &c);
    if (is_flex && lv_area_get_width(&c) > 0 && lv_area_get_height(&c) > 0) {
      for (const lv_area_t& prev : prev_areas) {
        if (areas_overlap(prev, c)) {
          char msg[200];
          std::snprintf(msg, sizeof(msg),
                        "flex children overlap: (%d,%d)-(%d,%d) and "
                        "(%d,%d)-(%d,%d)",
                        prev.x1, prev.y1, prev.x2, prev.y2, c.x1, c.y1, c.x2,
                        c.y2);
          layout_fail(context, msg);
        }
      }
      prev_areas.push_back(c);
    }
  }
}

bool tree_has_visible_label_text(lv_obj_t* obj, const char* text) {
  if (obj == nullptr || lv_obj_has_flag(obj, LV_OBJ_FLAG_HIDDEN)) return false;
  if (lv_obj_check_type(obj, &lv_label_class)) {
    const char* current = lv_label_get_text(obj);
    if (current != nullptr && std::strcmp(current, text) == 0) return true;
  }
  const uint32_t count = lv_obj_get_child_count(obj);
  for (uint32_t i = 0; i < count; ++i) {
    if (tree_has_visible_label_text(lv_obj_get_child(obj, i), text)) {
      return true;
    }
  }
  return false;
}

bool any_visible_label_text(const char* text) {
  return tree_has_visible_label_text(lv_screen_active(), text) ||
         tree_has_visible_label_text(lv_layer_top(), text);
}

void collect_visible_checkboxes(lv_obj_t* obj, std::vector<lv_obj_t*>& out) {
  if (obj == nullptr || lv_obj_has_flag(obj, LV_OBJ_FLAG_HIDDEN)) return;
  if (lv_obj_check_type(obj, &lv_checkbox_class)) out.push_back(obj);
  const uint32_t count = lv_obj_get_child_count(obj);
  for (uint32_t i = 0; i < count; ++i) {
    collect_visible_checkboxes(lv_obj_get_child(obj, i), out);
  }
}

int visible_top_layer_children() {
  lv_obj_t* top = lv_layer_top();
  if (top == nullptr) return 0;
  int visible = 0;
  const uint32_t count = lv_obj_get_child_count(top);
  for (uint32_t i = 0; i < count; ++i) {
    lv_obj_t* child = lv_obj_get_child(top, i);
    if (child != nullptr && !lv_obj_has_flag(child, LV_OBJ_FLAG_HIDDEN)) {
      ++visible;
    }
  }
  return visible;
}

struct CheckboxMarkStats {
  int mark_px = 0;
  int accent_px = 0;
};

/** Inspect the rendered pixel box of a checkbox indicator interior (inset by
 * indicator border_width + 1 px). Count solid Accent fill pixels (`accent_px`)
 * and core glyph pixels (`mark_px`) that are closer to DarkText than to Accent
 * or PanelAlt (so rounded corners/borders/background are ignored); pure black
 * 0x0000 is never counted as a mark pixel. Indicator border/padding are read
 * from LV_PART_INDICATOR | LV_STATE_CHECKED first, falling back to LVGL's
 * resolved part style. */
CheckboxMarkStats checkbox_mark_pixels(lv_obj_t* checkbox) {
  CheckboxMarkStats stats;
  if (checkbox == nullptr) return stats;
  lv_area_t area{};
  lv_obj_get_coords(checkbox, &area);
  const int32_t font_h = lv_font_get_line_height(
      lv_obj_get_style_text_font(checkbox, LV_PART_MAIN));
  const int32_t border =
      lv_obj_get_style_border_width(checkbox, LV_PART_MAIN);
  const lv_style_selector_t indicator_checked =
      static_cast<lv_style_selector_t>(LV_PART_INDICATOR | LV_STATE_CHECKED);
  auto indicator_metric = [&](lv_style_prop_t prop) -> int32_t {
    lv_style_value_t value{};
    if (lv_obj_get_local_style_prop(checkbox, prop, &value,
                                    indicator_checked) == LV_STYLE_RES_FOUND) {
      return static_cast<int32_t>(value.num);
    }
    return static_cast<int32_t>(
        lv_obj_get_style_prop(checkbox, LV_PART_INDICATOR, prop).num);
  };
  const int32_t pad_left_ind =
      indicator_metric(LV_STYLE_PAD_LEFT);
  const int32_t pad_right_ind =
      indicator_metric(LV_STYLE_PAD_RIGHT);
  const int32_t pad_top_ind =
      indicator_metric(LV_STYLE_PAD_TOP);
  const int32_t pad_bottom_ind =
      indicator_metric(LV_STYLE_PAD_BOTTOM);
  const int32_t indicator_border =
      indicator_metric(LV_STYLE_BORDER_WIDTH);
  const int32_t x1 = area.x1 +
                     lv_obj_get_style_pad_left(checkbox, LV_PART_MAIN) + border;
  const int32_t y1 = area.y1 +
                     lv_obj_get_style_pad_top(checkbox, LV_PART_MAIN) + border;
  const int32_t x2 = x1 + font_h + pad_left_ind + pad_right_ind - 1;
  const int32_t y2 = y1 + font_h + pad_top_ind + pad_bottom_ind - 1;
  const int32_t inset = indicator_border + 1;
  auto color_dist2 = [](uint16_t a, uint16_t b) {
    const int dr = static_cast<int>((a >> 11) & 0x1F) -
                   static_cast<int>((b >> 11) & 0x1F);
    const int dg = static_cast<int>((a >> 5) & 0x3F) -
                   static_cast<int>((b >> 5) & 0x3F);
    const int db = static_cast<int>(a & 0x1F) -
                   static_cast<int>(b & 0x1F);
    return dr * dr + dg * dg + db * db;
  };
  const uint16_t accent = lv_color_to_u16(
      tablo::ui::role_color(tablo::ui::UiColorRole::Accent));
  const uint16_t dark = lv_color_to_u16(
      tablo::ui::role_color(tablo::ui::UiColorRole::DarkText));
  const uint16_t background = lv_color_to_u16(
      tablo::ui::role_color(tablo::ui::UiColorRole::PanelAlt));
  for (int32_t y = y1 + inset; y <= y2 - inset; ++y) {
    for (int32_t x = x1 + inset; x <= x2 - inset; ++x) {
      if (x < 0 || y < 0 || x >= kWidth || y >= kHeight) continue;
      const uint16_t pixel = g_framebuffer[y * kWidth + x];
      if (pixel == 0x0000) continue;
      if (pixel == accent) {
        ++stats.accent_px;
        continue;
      }
      const int dark_dist = color_dist2(pixel, dark);
      if (dark_dist < color_dist2(pixel, accent) &&
          dark_dist < color_dist2(pixel, background)) {
        ++stats.mark_px;
      }
    }
  }
  return stats;
}

void assert_layout_valid(lv_obj_t* root, const char* context) {
  if (root != nullptr) {
    lv_obj_update_layout(root);
    validate_layout_tree(root, nullptr, context, true);
  }
  lv_obj_t* top = lv_layer_top();
  if (top != nullptr) {
    lv_obj_update_layout(top);
    if (top != root) {
      validate_layout_tree(top, nullptr, context, false);
    }
  }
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
  check(state.docker.valid && state.docker.count == 6 &&
            state.docker.cpu_pct == 18 && state.docker.ram_pct == 41,
        "docker containers/resources from mock");
  check(std::strcmp(state.docker.containers[0].name, "nextcloud") == 0 &&
            std::strcmp(state.docker.containers[5].name, "paperless") == 0,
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
  assert_layout_valid(lv_screen_active(), "dashboard-01");
  const uint32_t dashboard_hash = framebuffer_checksum();
  lv_obj_t* dashboard = lv_screen_active();
  check(tablo::ui_test_current_home_page() == 0, "home page 0 is active");
  check(tablo::ui_test_calendar_rows(2026, 12, 14) == 5,
        "December 2026 calendar has 5 week rows");
  check(tablo::ui_test_calendar_rows(2026, 8, 14) == 6,
        "August 2026 calendar has 6 week rows");
  tablo::ui_test_set_calendar_date(2026, 8, 14);
  render_frames(10);
  check(framebuffer_has_content(), "6-week calendar rendered");
  dump_screen("calendar-6weeks");
  assert_layout_valid(lv_screen_active(), "calendar-6weeks");
  check(tablo::ui_test_clock_footer_gap() >= tablo::ui::UI_GAP,
        "6-week calendar keeps a gap above the note divider");

  for (int fmt = 0; fmt < 3; ++fmt) {
    state.date_format = static_cast<tablo::DateFormat>(fmt);
    tablo::g_state.set(state);
    tablo::ui_update(state);
    tablo::ui_test_set_calendar_date(2026, 8, 14, fmt);
    render_frames(3);
    const char* date_text = tablo::ui_test_clock_date_text();
    const bool applied =
        fmt == 0 ? std::strstr(date_text, " \xC2\xB7 ") != nullptr
                 : (fmt == 1 ? std::strstr(date_text, ", ") != nullptr
                             : std::strchr(date_text, '.') != nullptr);
    char ctx[40];
    std::snprintf(ctx, sizeof(ctx), "date-format-%d", fmt);
    check(applied, ctx);
    assert_layout_valid(lv_screen_active(), ctx);
  }
  state.date_format = tablo::DateFormat::DayMonthWeekday;
  tablo::g_state.set(state);
  tablo::ui_update(state);
  render_frames(5);
  {
    const tablo::AppState saved = state;
    state.time.valid = false;
    tablo::g_state.set(state);
    tablo::ui_update(state);
    render_frames(5);
    check(tree_has_visible_label_text(lv_screen_active(), "Время не получено"),
          "time-invalid placeholder visible");
    assert_layout_valid(lv_screen_active(), "dashboard-01-time-invalid");
    state = saved;
    tablo::g_state.set(state);
    tablo::ui_update(state);
    render_frames(5);
  }

  /* --------------------------------------------------------------- swipes */
  swipe(420, 80, 300);
  check(tablo::ui_test_current_home_page() == 1,
        "swipe left on page 01 opens page 02");
  render_frames(10);
  dump_screen("dashboard-02-weather");
  assert_layout_valid(lv_screen_active(), "dashboard-02-weather");
  {
    const tablo::AppState saved_weather = state;
    std::snprintf(state.weather.condition,
                  sizeof(state.weather.condition),
                  "Long weather condition");
    tablo::g_state.set(state);
    tablo::ui_update(state);
    render_frames(5);
    assert_layout_valid(lv_screen_active(), "weather-long-condition");
    state = saved_weather;
    tablo::g_state.set(state);
    tablo::ui_update(state);
    render_frames(5);

    state = saved_weather;
    state.weather.valid = false;
    std::snprintf(state.weather.status, sizeof(state.weather.status),
                  "Нет связи");
    tablo::g_state.set(state);
    tablo::ui_update(state);
    render_frames(5);
    check(tree_has_visible_label_text(lv_screen_active(), "нет связи"),
          "weather invalid status visible");
    assert_layout_valid(lv_screen_active(), "dashboard-02-weather-invalid");

    state = saved_weather;
    state.weather.valid = true;
    state.weather.aqi = 175;
    tablo::g_state.set(state);
    tablo::ui_update(state);
    render_frames(5);
    check(tree_has_visible_label_text(lv_screen_active(), "175"),
          "high AQI value visible");
    assert_layout_valid(lv_screen_active(), "dashboard-02-weather-high-aqi");
    state = saved_weather;
    tablo::g_state.set(state);
    tablo::ui_update(state);
    render_frames(5);
  }
  swipe(420, 80, 300);
  check(tablo::ui_test_current_home_page() == 2,
        "swipe left on page 02 opens page 03");
  swipe(420, 80, 300);
  check(tablo::ui_test_current_home_page() == 3,
        "swipe left on page 03 opens page 04");
  assert_layout_valid(lv_screen_active(), "dashboard-04-transfers");
  {
    const tablo::AppState saved = state;
    state.transmission.active = 65535;
    state.transmission.queued = 65535;
    tablo::g_state.set(state);
    tablo::ui_update(state);
    render_frames(5);
    assert_layout_valid(lv_screen_active(), "dashboard-04-transfers-long-tx-active");
    state = saved;
    tablo::g_state.set(state);
    tablo::ui_update(state);
    render_frames(5);
  }
  swipe(420, 80, 300);
  check(tablo::ui_test_current_home_page() == 3,
        "swipe left on the last page does not wrap");
  swipe(80, 420, 300);
  check(tablo::ui_test_current_home_page() == 2,
        "swipe right on page 04 returns to page 03");
  swipe(80, 420, 300);
  check(tablo::ui_test_current_home_page() == 1,
        "swipe right on page 03 returns to page 02");
  swipe(80, 420, 300);
  check(tablo::ui_test_current_home_page() == 0,
        "swipe right on page 02 returns to page 01");
  swipe(80, 420, 300);
  check(tablo::ui_test_current_home_page() == 0,
        "swipe right on the first page does not wrap");

  /* ---------------------------------------------------------- dashboard 02 */
  tablo::ui_test_show_dashboard_page(2);
  tablo::ui_update(state);
  render_frames(40);
  check(lv_screen_active() != dashboard, "network dashboard loaded");
  check(tablo::ui_test_current_home_page() == 2, "home page 2 is active");
  check(framebuffer_has_content(), "network dashboard rendered pixels");
  dump_screen("dashboard-02");
  assert_layout_valid(lv_screen_active(), "dashboard-03-network");
  {
    const tablo::AppState saved = state;
    state.opencode.valid = true;
    state.opencode.online = true;
    state.opencode.stale = false;
    state.opencode.peak = true;
    tablo::g_state.set(state);
    tablo::ui_update(state);
    render_frames(5);
    check(tree_has_visible_label_text(lv_screen_active(), "PEAK x2"),
          "opencode peak badge visible");
    assert_layout_valid(lv_screen_active(), "dashboard-03-network-peak");
    state = saved;
    tablo::g_state.set(state);
    tablo::ui_update(state);
    render_frames(5);
  }
  const uint32_t network_day_hash = framebuffer_checksum();
  check(network_day_hash != dashboard_hash,
        "network dashboard changed the framebuffer");

  tablo::ui_test_show_settings();
  render_frames(10);
  check(lv_screen_active() != dashboard, "settings opened from page 03");
  tablo::ui_test_go_home();
  render_frames(10);
  check(tablo::ui_test_current_home_page() == 2 &&
            lv_screen_active() != dashboard,
        "home returns to the last dashboard page");

  state.night_mode = true;
  state.display_mode = tablo::DisplayMode::Night;
  tablo::g_state.set(state);
  tablo::ui_update(state);
  render_frames(30);
  check(framebuffer_has_content(), "network dashboard night theme rendered");
  assert_layout_valid(lv_screen_active(), "dashboard-night");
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

  tablo::ui_test_show_dashboard_page(3);
  check(render_until_home_page(0, 140),
        "rotation wrapped from the last page to the first");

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
  assert_layout_valid(lv_screen_active(), "settings");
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
  assert_layout_valid(lv_screen_active(), "schedule");
  tablo::ui_test_open_schedule_picker();
  render_frames(10);
  check(tablo::ui_test_schedule_picker_visible(),
        "schedule time picker shown");
  assert_layout_valid(lv_screen_active(), "schedule-time-picker");
  tablo::ui_test_close_schedule_picker();
  render_frames(5);
  state.display_mode = tablo::DisplayMode::Day;
  state.schedule.enabled = false;
  tablo::g_state.set(state);

  state.brightness = 80;
  state.evening_brightness = 48;
  state.night_brightness = 20;
  state.backlight_pwm_hz = 1000;
  state.backlight_min_duty = 14;
  tablo::g_state.set(state);
  tablo::ui_test_show_brightness();
  tablo::ui_update(state);
  render_frames(30);
  check(lv_screen_active() != dashboard, "brightness screen loaded");
  check(framebuffer_has_content(),
        "brightness screen rendered visible pixels");
  dump_screen("brightness");
  assert_layout_valid(lv_screen_active(), "brightness");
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

  tablo::ui_test_open_brightness_choice(0);
  render_frames(10);
  check(tablo::ui_test_brightness_choice_visible(),
        "backlight PWM choice modal shown");
  assert_layout_valid(lv_screen_active(), "brightness-pwm-modal");
  tablo::ui_test_brightness_choice_select(4);
  tablo::ui_test_brightness_choice_save();
  render_frames(5);
  check(!tablo::ui_test_brightness_choice_visible(),
        "backlight PWM modal closed after save");
  check(tablo::g_state.snapshot().backlight_pwm_hz == 5000,
        "backlight PWM frequency saved");
  state = tablo::g_state.snapshot();
  tablo::ui_update(state);

  tablo::ui_test_open_brightness_choice(1);
  render_frames(10);
  check(tablo::ui_test_brightness_choice_visible(),
        "backlight minimum duty modal shown");
  assert_layout_valid(lv_screen_active(), "brightness-min-duty-modal");
  tablo::ui_test_brightness_choice_select(5);
  tablo::ui_test_brightness_choice_save();
  render_frames(5);
  check(tablo::g_state.snapshot().backlight_min_duty == 25,
        "backlight minimum duty saved");
  check(tablo::g_state.snapshot().backlight_pwm_hz == 5000,
        "minimum duty change keeps PWM frequency");
  state = tablo::g_state.snapshot();
  tablo::ui_update(state);

  tablo::ui_test_open_brightness_choice(0);
  render_frames(5);
  tablo::ui_test_brightness_choice_cancel();
  render_frames(5);
  check(!tablo::ui_test_brightness_choice_visible(),
        "backlight PWM modal cancels without saving");

  state = tablo::g_state.snapshot();
  state.backlight_pwm_hz = 1234;
  state.backlight_min_duty = 33;
  tablo::g_state.set(state);
  tablo::ui_update(state);
  tablo::ui_test_open_brightness_choice(0);
  render_frames(5);
  tablo::ui_test_brightness_choice_select(8);
  tablo::ui_test_brightness_choice_save();
  render_frames(5);
  check(tablo::g_state.snapshot().backlight_pwm_hz == 1234,
        "custom backlight PWM value preserved from modal");
  tablo::ui_test_open_brightness_choice(1);
  render_frames(5);
  tablo::ui_test_brightness_choice_select(9);
  tablo::ui_test_brightness_choice_save();
  render_frames(5);
  check(tablo::g_state.snapshot().backlight_min_duty == 33,
        "custom minimum duty preserved from modal");
  state = tablo::g_state.snapshot();
  tablo::ui_update(state);

  tablo::ui_test_open_brightness_choice(0);
  render_frames(5);
  check(tablo::ui_test_brightness_choice_visible(),
        "backlight modal open before leaving brightness screen");
  tablo::ui_test_show_options();
  render_frames(5);
  check(!tablo::ui_test_brightness_choice_visible(),
        "backlight modal closed when leaving brightness screen");

  /* ---------------------------------------------------------------- options */
  tablo::ui_test_show_options();
  tablo::ui_update(state);
  render_frames(30);
  check(lv_screen_active() != dashboard, "options screen loaded");
  check(framebuffer_has_content(), "options screen rendered visible pixels");
  assert_layout_valid(lv_screen_active(), "options");
  const uint32_t options_hash = framebuffer_checksum();
  check(options_hash != settings_hash, "options screen changed the framebuffer");

  tablo::ui_test_open_options_choice(0);
  render_frames(10);
  check(tablo::ui_test_options_choice_visible(),
        "timezone modal shown");
  assert_layout_valid(lv_screen_active(), "options-timezone-modal");
  tablo::ui_test_cancel_options_choice();
  render_frames(5);
  tablo::ui_test_open_options_choice(1);
  render_frames(10);
  check(tablo::ui_test_options_choice_visible(),
        "date format modal shown");
  assert_layout_valid(lv_screen_active(), "options-date-format-modal");
  tablo::ui_test_cancel_options_choice();
  render_frames(5);

  char saved_timezone[sizeof(state.timezone)] = {};
  std::snprintf(saved_timezone, sizeof(saved_timezone), "%s", state.timezone);
  const tablo::DateFormat saved_format = state.date_format;
  tablo::ui_test_open_options_choice(0);
  render_frames(5);
  tablo::ui_test_options_choice_select(17);  // UTC+5
  tablo::ui_test_save_options_choice();
  render_frames(5);
  check(!tablo::ui_test_options_choice_visible(),
        "timezone modal saved and closed");
  check(std::strcmp(tablo::g_state.snapshot().timezone, "UTC-5") == 0,
        "timezone modal stored selected offset");
  tablo::ui_test_open_options_choice(1);
  render_frames(5);
  tablo::ui_test_options_choice_select(2);  // Numeric
  tablo::ui_test_save_options_choice();
  render_frames(5);
  check(!tablo::ui_test_options_choice_visible(),
        "date format modal saved and closed");
  check(tablo::g_state.snapshot().date_format == tablo::DateFormat::Numeric,
        "date format modal stored selected format");
  tablo::platform().setTimezone(saved_timezone);
  tablo::platform().setDateFormat(saved_format);
  state = tablo::g_state.snapshot();
  tablo::ui_update(state);
  render_frames(5);

  tablo::ui_test_open_rotation_modal();
  render_frames(10);
  check(tablo::ui_test_rotation_modal_visible(), "rotation modal shown");
  check(framebuffer_has_content(), "rotation modal rendered");
  assert_layout_valid(lv_screen_active(), "options-rotation-modal");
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
  tablo::ui_test_rotation_select(6);  // custom entry index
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
  assert_layout_valid(lv_screen_active(), "system");

  /* ------------------------------------------------------- external services */
  tablo::ui_test_show_external();
  tablo::ui_update(state);
  render_frames(30);
  check(lv_screen_active() != dashboard, "external service list loaded");
  check(framebuffer_has_content(), "external service list rendered pixels");
  assert_layout_valid(lv_screen_active(), "external-services");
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
  assert_layout_valid(lv_screen_active(), "service-purifier");
  dump_screen("service-purifier");

  tablo::ui_test_edit_external_ip();
  render_frames(10);
  check(tablo::ui_test_external_modal_visible(), "external IP modal shown");
  assert_layout_valid(lv_screen_active(), "external-ip-modal");
  const tablo::ExternalInfo external_before_ip =
      tablo::g_state.snapshot().external;
  tablo::ui_test_set_external_text("999.999.999.999");
  tablo::ui_test_save_external();
  render_frames(5);
  check(tablo::ui_test_external_modal_visible(),
        "invalid external IP keeps the modal open");
  check(any_visible_label_text("Неверный IPv4, пример: 192.0.2.50"),
        "external IP validation error shown");
  check(std::strcmp(tablo::g_state.snapshot().external.ip,
                    external_before_ip.ip) == 0,
        "invalid external IP does not overwrite state");
  assert_layout_valid(lv_screen_active(), "external-ip-error-modal");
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
  assert_layout_valid(lv_screen_active(), "external-token-modal");
  const tablo::ExternalInfo external_before_token =
      tablo::g_state.snapshot().external;
  tablo::ui_test_set_external_text("bad-token");
  tablo::ui_test_save_external();
  render_frames(5);
  check(tablo::ui_test_external_modal_visible(),
        "invalid token keeps the modal open");
  check(any_visible_label_text("Нужно ровно 32 hex-символа"),
        "external token validation error shown");
  check(tablo::g_state.snapshot().external.token_set ==
                external_before_token.token_set &&
            std::strcmp(tablo::g_state.snapshot().external.ip,
                        external_before_token.ip) == 0,
        "invalid external token does not overwrite state");
  assert_layout_valid(lv_screen_active(), "external-token-error-modal");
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
  assert_layout_valid(lv_screen_active(), "external-interval-modal");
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
  tablo::ui_test_external_interval_select(5);  // custom entry index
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
  assert_layout_valid(lv_screen_active(), "service-docker");
  dump_screen("service-docker");

  tablo::ui_test_service_edit_field(0);
  render_frames(5);
  check(tablo::ui_test_service_modal_visible(), "docker URL modal shown");
  assert_layout_valid(lv_screen_active(), "docker-url-modal");
  char docker_url_before[160] = {};
  std::snprintf(docker_url_before, sizeof(docker_url_before), "%s",
                tablo::g_state.snapshot().docker.url);
  tablo::ui_test_service_set_text("ftp://192.0.2.10");
  tablo::ui_test_service_save();
  render_frames(5);
  check(tablo::ui_test_service_modal_visible(),
        "invalid docker URL keeps modal open");
  check(any_visible_label_text("URL: http:// или https://"),
        "docker URL validation error shown");
  check(std::strcmp(tablo::g_state.snapshot().docker.url,
                    docker_url_before) == 0,
        "invalid docker URL does not overwrite state");
  assert_layout_valid(lv_screen_active(), "docker-url-error-modal");
  tablo::ui_test_service_set_text("http://192.0.2.10:2375");
  tablo::ui_test_service_save();
  render_frames(10);
  check(!tablo::ui_test_service_modal_visible(),
        "valid docker URL closes modal");
  check(std::strcmp(tablo::g_state.snapshot().docker.url,
                    "http://192.0.2.10:2375") == 0,
        "docker URL saved");

  tablo::ui_test_service_edit_field(0);
  render_frames(5);
  tablo::ui_test_service_save();
  render_frames(5);
  check(!tablo::ui_test_service_modal_visible(),
        "empty URL edit closes the modal");
  check(std::strcmp(tablo::g_state.snapshot().docker.url,
                    "http://192.0.2.10:2375") == 0,
        "empty URL edit keeps the current URL");

  tablo::ui_test_service_edit_field(2);
  render_frames(5);
  check(tablo::ui_test_service_modal_visible(), "docker token modal shown");
  assert_layout_valid(lv_screen_active(), "docker-token-modal");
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
  assert_layout_valid(lv_screen_active(), "docker-interval-modal");
  tablo::ui_test_service_interval_select(3);
  tablo::ui_test_service_interval_save();
  render_frames(10);
  check(tablo::g_state.snapshot().docker.interval_s == 600,
        "docker interval saved");
  check(tablo::test_platform_docker_calls() >= 3,
        "docker platform setter called");
  {
    tablo::AppState custom_state = tablo::g_state.snapshot();
    custom_state.docker.interval_s = 45;
    tablo::g_state.set(custom_state);
    tablo::ui_update(custom_state);
    tablo::ui_test_service_open_interval();
    render_frames(5);
    tablo::ui_test_service_interval_select(6);  // custom entry index
    tablo::ui_test_service_interval_save();
    render_frames(5);
    check(tablo::g_state.snapshot().docker.interval_s == 45,
          "custom docker interval selection preserved");
  }

  tablo::ui_test_service_check();
  render_frames(5);
  check(tablo::test_platform_service_refresh_calls() >= 1,
        "service check button requests a refresh");

  tablo::ui_test_service_open_containers();
  render_frames(10);
  check(tablo::ui_test_service_containers_visible(),
        "docker containers modal shown");
  check(framebuffer_has_content(), "docker containers modal rendered");
  assert_layout_valid(lv_screen_active(), "docker-containers-modal");
  dump_screen("docker-containers-modal");
  {
    std::vector<lv_obj_t*> checkboxes;
    collect_visible_checkboxes(lv_layer_top(), checkboxes);
    check(!checkboxes.empty(), "docker container checkbox found");
    if (!checkboxes.empty()) {
      lv_obj_t* checkbox = checkboxes[0];
      lv_obj_t* row = lv_obj_get_parent(checkbox);
      check(row != nullptr && lv_obj_has_flag(row, LV_OBJ_FLAG_CLICKABLE),
            "docker container row is clickable");
      check(!lv_obj_has_state(checkbox, LV_STATE_CHECKED),
            "docker container row starts unchecked");
      lv_obj_send_event(row, LV_EVENT_CLICKED, nullptr);
      render_frames(5);
      check(lv_obj_has_state(checkbox, LV_STATE_CHECKED),
            "docker container row click checks item");
      check(any_visible_label_text("Выбрано 1 из 6"),
            "docker container row click updates hint");
      lv_obj_send_event(row, LV_EVENT_CLICKED, nullptr);
      render_frames(5);
      check(!lv_obj_has_state(checkbox, LV_STATE_CHECKED),
            "docker container row second click unchecks item");
      check(any_visible_label_text("Ничего не выбрано — первые 6"),
            "docker container row unclick restores empty hint");
    }
  }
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
  {
    const tablo::AppState saved = tablo::g_state.snapshot();
    tablo::AppState six = saved;
    six.docker.available_count = 7;
    six.docker.selected_count = 0;
    for (int i = 0; i < 7; ++i) {
      std::snprintf(six.docker.available[i].name,
                    sizeof(six.docker.available[i].name), "service-%d", i);
      std::snprintf(six.docker.available[i].state,
                    sizeof(six.docker.available[i].state), "up");
    }
    tablo::g_state.set(six);
    tablo::ui_update(six);
    render_frames(5);
    tablo::ui_test_service_open_containers();
    render_frames(5);
    assert_layout_valid(lv_screen_active(), "docker-containers-seven-modal");
    for (int i = 0; i < 7; ++i) {
      tablo::ui_test_service_container_toggle(i);
    }
    render_frames(5);
    check(any_visible_label_text("Выбрано 7 из 6"),
          "docker containers over-limit hint shown");
    const int selection_calls_before =
        tablo::test_platform_docker_selection_calls();
    tablo::ui_test_service_containers_save();
    render_frames(5);
    check(tablo::ui_test_service_containers_visible(),
          "docker containers over-limit save blocked");
    check(any_visible_label_text("Можно выбрать не более 6"),
          "docker containers over-limit warning shown");
    check(tablo::test_platform_docker_selection_calls() ==
              selection_calls_before,
          "docker containers over-limit not saved");
    assert_layout_valid(lv_screen_active(),
                        "docker-containers-limit-warning");
    tablo::ui_test_service_containers_cancel();
    render_frames(5);
    check(!tablo::ui_test_service_containers_visible(),
          "docker containers limit modal cancelled");

    tablo::AppState empty = saved;
    empty.docker.available_count = 0;
    empty.docker.selected_count = 0;
    empty.docker.count = 0;
    tablo::g_state.set(empty);
    tablo::ui_update(empty);
    render_frames(5);
    tablo::ui_test_service_open_containers();
    render_frames(5);
    check(tablo::ui_test_service_containers_visible(),
          "docker containers empty modal shown");
    check(any_visible_label_text(
              "Список не получен. Закройте окно и нажмите «Проверить сейчас»."),
          "docker containers empty state visible");
    assert_layout_valid(lv_screen_active(),
                        "docker-containers-empty-modal");
    tablo::ui_test_service_containers_cancel();
    render_frames(5);
    tablo::g_state.set(saved);
    tablo::ui_update(saved);
    render_frames(5);
  }
  tablo::ui_test_show_dashboard_page(3);
  tablo::ui_update(tablo::g_state.snapshot());
  render_frames(20);
  check(framebuffer_has_content(), "filtered docker dashboard rendered");
  assert_layout_valid(lv_screen_active(), "dashboard-docker-filtered");
  dump_screen("dashboard-02-docker-filtered");
  {
    const tablo::AppState saved = tablo::g_state.snapshot();
    tablo::AppState long_state = saved;
    std::snprintf(long_state.docker.containers[0].name,
                  sizeof(long_state.docker.containers[0].name),
                  "very-long-container-name-12345");
    tablo::g_state.set(long_state);
    tablo::ui_update(long_state);
    render_frames(5);
    assert_layout_valid(lv_screen_active(), "docker-long-name");
    tablo::g_state.set(saved);
    tablo::ui_update(saved);
    render_frames(5);
    const char* const failed_states[2] = {"exited", "paused"};
    const tablo::DisplayMode docker_modes[3] = {
        tablo::DisplayMode::Day, tablo::DisplayMode::Evening,
        tablo::DisplayMode::Night};
    for (int mode_index = 0; mode_index < 3; ++mode_index) {
      for (const char* container_state : failed_states) {
        tablo::AppState state_copy = saved;
        state_copy.display_mode = docker_modes[mode_index];
        state_copy.night_mode = docker_modes[mode_index] == tablo::DisplayMode::Night;
        std::snprintf(state_copy.docker.containers[0].name,
                      sizeof(state_copy.docker.containers[0].name),
                      "very-long-container-name-12345");
        std::snprintf(state_copy.docker.containers[0].state,
                      sizeof(state_copy.docker.containers[0].state), "%s",
                      container_state);
        tablo::g_state.set(state_copy);
        tablo::ui_update(state_copy);
        render_frames(5);
        char ctx[80];
        std::snprintf(ctx, sizeof(ctx),
                      "dashboard-04-transfers-docker-%s-%d",
                      container_state, mode_index);
        check(tree_has_visible_label_text(lv_screen_active(), container_state),
              ctx);
        assert_layout_valid(lv_screen_active(), ctx);
      }
    }
    tablo::g_state.set(saved);
    tablo::ui_update(saved);
    render_frames(5);
  }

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
  assert_layout_valid(lv_screen_active(), "service-transmission");
  dump_screen("service-transmission");

  tablo::ui_test_set_service_footer_text(
      "Ошибка: не удалось подключиться к Transmission RPC. Проверьте URL, "
      "логин и пароль, затем повторите попытку.");
  render_frames(5);
  assert_layout_valid(lv_screen_active(), "service-transmission-long-footer");
  tablo::ui_test_set_service_footer_text(
      "Настройки сохраняются автоматически");
  render_frames(5);

  tablo::ui_test_service_edit_field(0);
  render_frames(5);
  assert_layout_valid(lv_screen_active(), "transmission-url-modal");
  tablo::ui_test_service_set_text("http://192.0.2.11:9091/transmission/rpc");
  tablo::ui_test_service_save();
  render_frames(10);
  check(std::strcmp(tablo::g_state.snapshot().transmission.url,
                    "http://192.0.2.11:9091/transmission/rpc") == 0,
        "transmission URL saved");

  tablo::ui_test_service_edit_field(1);
  render_frames(5);
  assert_layout_valid(lv_screen_active(), "transmission-user-modal");
  tablo::ui_test_service_set_text("tablo");
  tablo::ui_test_service_save();
  render_frames(10);
  check(std::strcmp(tablo::g_state.snapshot().transmission.user, "tablo") == 0,
        "transmission user saved");

  tablo::ui_test_service_edit_field(2);
  render_frames(5);
  check(tablo::ui_test_service_modal_visible(),
        "transmission password modal shown");
  assert_layout_valid(lv_screen_active(), "transmission-password-modal");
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
  assert_layout_valid(lv_screen_active(), "service-opencode");
  dump_screen("service-opencode");

  tablo::ui_test_service_edit_field(0);
  render_frames(5);
  assert_layout_valid(lv_screen_active(), "opencode-url-modal");
  tablo::ui_test_service_set_text("http://192.0.2.13:8099/status");
  tablo::ui_test_service_save();
  render_frames(10);
  check(std::strcmp(tablo::g_state.snapshot().opencode.url,
                    "http://192.0.2.13:8099/status") == 0,
        "opencode URL saved");

  tablo::ui_test_service_edit_field(2);
  render_frames(5);
  assert_layout_valid(lv_screen_active(), "opencode-token-modal");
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
  assert_layout_valid(lv_screen_active(), "wifi");
  check(framebuffer_checksum() != options_hash,
        "wifi screen changed the framebuffer");

  tablo::ui_test_click_wifi_connect();
  render_frames(40);
  check(tablo::ui_test_wifi_password_visible(), "wifi password modal shown");
  check(framebuffer_has_content(), "wifi password modal rendered");
  assert_layout_valid(lv_screen_active(), "wifi-password-modal");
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
  assert_layout_valid(lv_screen_active(), "ota-modal");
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
  assert_layout_valid(lv_screen_active(), "ota-modal-progress");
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
  assert_layout_valid(lv_screen_active(), "ota-modal-complete");
  check(!tablo::ui_test_version_highlighted(),
        "version highlight clears when OTA is inactive");

  state.night_mode = true;
  state.display_mode = tablo::DisplayMode::Night;
  tablo::g_state.set(state);
  tablo::ui_update(state);
  render_frames(20);
  check(framebuffer_has_content(), "night theme rendered");
  assert_layout_valid(lv_screen_active(), "ota-modal-night");

  state.night_mode = false;
  state.display_mode = tablo::DisplayMode::Day;
  tablo::g_state.set(state);
  tablo::ui_update(state);
  render_frames(10);

  tablo::ui_test_hide_update_modal();
  tablo::ui_update(state);
  render_frames(10);
  check(!tablo::ui_test_update_modal_visible(), "OTA modal hidden");
  check(tablo::ui_test_update_modal_overlay_hidden(),
        "OTA overlay is actually hidden");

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
  assert_layout_valid(lv_screen_active(), "setup-choice");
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
                "Шаблон tablo-config.example.json готов. Проверьте параметры и "
                "извлеките карту.");
  std::snprintf(state.setup.hint, sizeof(state.setup.hint),
                "Длинная подсказка: извлеките карту microSD, измените файл и "
                "вставьте обратно без перезагрузки.");
  tablo::g_state.set(state);
  tablo::ui_update(state);
  render_frames(30);
  check(framebuffer_checksum() != setup_hash,
        "setup SD mode changed the framebuffer");
  assert_layout_valid(lv_screen_active(), "setup-sd");

  state.setup.mode = tablo::SetupMode::Wifi;
  std::snprintf(state.setup.status, sizeof(state.setup.status),
                "Connection failed: SH1122 sensor not found. Check the wiring "
                "and power rail, then reboot and retry setup. Error 0x27. "
                "Details: SPI timeout, checksum mismatch, retry limit reached.");
  std::snprintf(state.setup.hint, sizeof(state.setup.hint),
                "Длинная подсказка: проверьте подключение телефона к точке "
                "доступа и повторите сохранение настроек.");
  tablo::g_state.set(state);
  tablo::ui_update(state);
  render_frames(10);
  assert_layout_valid(lv_screen_active(), "setup-wifi");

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
  assert_layout_valid(lv_screen_active(), "sd-import-modal");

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
  assert_layout_valid(lv_screen_active(), "sd-import-error-modal");

  state.sd_import.invalid = false;
  tablo::g_state.set(state);
  tablo::ui_update(state);
  render_frames(10);
  check(!tablo::ui_test_sd_import_modal_visible(),
        "invalid SD config modal hidden");

  {
    const char* const long_error =
        "Ошибка конфига:\nadmin_password: минимум 8 символов.\n"
        "Проверьте файл tablo-config.json и повторите сохранение.";
    char expected[192] = {};
    size_t out = 0;
    for (size_t i = 0; long_error[i] != '\0' && out + 1 < sizeof(expected);
         ++i) {
      const unsigned char c = static_cast<unsigned char>(long_error[i]);
      expected[out++] = (c < 0x20 || c == 0x7F) ? ' ' : static_cast<char>(c);
    }
    expected[out] = '\0';
    state.sd_import.error[0] = '\0';
    std::snprintf(state.sd_import.error, sizeof(state.sd_import.error), "%s",
                  long_error);
    state.sd_import.invalid = true;
    state.sd_import.event_id = 103;
    tablo::g_state.set(state);
    tablo::ui_update(state);
    render_frames(20);
    check(tablo::ui_test_sd_import_modal_visible(),
          "long SD config error modal shown");
    check(any_visible_label_text(expected),
          "long SD config error sanitized and visible");
    assert_layout_valid(lv_screen_active(), "sd-import-long-error-modal");
    state.sd_import.invalid = false;
    state.sd_import.error[0] = '\0';
    tablo::g_state.set(state);
    tablo::ui_update(state);
    render_frames(10);
    check(!tablo::ui_test_sd_import_modal_visible(),
          "long SD config error modal hidden");
  }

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

  /* ---------------------------------------------- themes on all home pages */
  state = tablo::g_state.snapshot();
  state.setup.active = false;
  state.sd_import.pending = false;
  state.sd_import.invalid = false;
  const tablo::DisplayMode theme_modes[3] = {
      tablo::DisplayMode::Day, tablo::DisplayMode::Evening,
      tablo::DisplayMode::Night};
  for (tablo::DisplayMode mode : theme_modes) {
    state.display_mode = mode;
    state.night_mode = mode == tablo::DisplayMode::Night;
    tablo::g_state.set(state);
    tablo::ui_update(state);
    for (int page = 0; page < 4; ++page) {
      tablo::ui_test_show_dashboard_page(page);
      tablo::ui_update(state);
      render_frames(10);
      char ctx[48];
      std::snprintf(ctx, sizeof(ctx), "theme-%d-page-%d",
                    static_cast<int>(mode), page);
      assert_layout_valid(lv_screen_active(), ctx);
    }
  }
  state.display_mode = tablo::DisplayMode::Day;
  state.night_mode = false;
  tablo::g_state.set(state);
  tablo::ui_update(state);
  tablo::ui_test_show_dashboard_page(0);
  render_frames(10);

  /* ------------------------------------- themes on settings/service screens */
  const tablo::DisplayMode extra_modes[2] = {
      tablo::DisplayMode::Evening, tablo::DisplayMode::Night};
  for (int tm = 0; tm < 2; ++tm) {
    state = tablo::g_state.snapshot();
    state.display_mode = extra_modes[tm];
    state.night_mode = extra_modes[tm] == tablo::DisplayMode::Night;
    state.setup.active = false;
    state.sd_import.pending = false;
    state.sd_import.invalid = false;
    tablo::g_state.set(state);
    tablo::ui_update(state);
    render_frames(5);
    const char* const mode_name = tm == 0 ? "evening" : "night";
    auto check_theme_screen = [&](const char* screen) {
      char ctx[64];
      std::snprintf(ctx, sizeof(ctx), "%s-%s", screen, mode_name);
      assert_layout_valid(lv_screen_active(), ctx);
    };
    tablo::ui_test_show_settings();
    tablo::ui_update(state);
    render_frames(5);
    check_theme_screen("settings");
    tablo::ui_test_show_schedule();
    tablo::ui_update(state);
    render_frames(5);
    check_theme_screen("schedule");
    tablo::ui_test_show_brightness();
    tablo::ui_update(state);
    render_frames(5);
    check_theme_screen("brightness");
    tablo::ui_test_show_options();
    tablo::ui_update(state);
    render_frames(5);
    check_theme_screen("options");
    tablo::ui_test_show_system();
    tablo::ui_update(state);
    render_frames(5);
    check_theme_screen("system");
    tablo::ui_test_show_external();
    tablo::ui_update(state);
    render_frames(5);
    check_theme_screen("external");
    tablo::ui_test_open_external_service(1);
    tablo::ui_update(state);
    render_frames(5);
    check_theme_screen("service");
    tablo::ui_test_show_wifi();
    tablo::ui_update(state);
    render_frames(5);
    check_theme_screen("wifi");
    state.setup.active = true;
    state.setup.mode = tablo::SetupMode::Choice;
    state.setup.status[0] = '\0';
    state.setup.hint[0] = '\0';
    tablo::g_state.set(state);
    tablo::ui_test_show_setup();
    tablo::ui_update(state);
    render_frames(5);
    check_theme_screen("setup");
    state.setup.active = false;
  }
  state = tablo::g_state.snapshot();
  state.display_mode = tablo::DisplayMode::Day;
  state.night_mode = false;
  state.setup.active = false;
  state.sd_import.pending = false;
  state.sd_import.invalid = false;
  tablo::g_state.set(state);
  tablo::ui_update(state);
  tablo::ui_test_show_dashboard_page(0);
  render_frames(10);

  /* ---------------------------------------- modals close on screen switch */
  {
    state = tablo::g_state.snapshot();
    state.display_mode = tablo::DisplayMode::Day;
    state.night_mode = false;
    state.setup.active = false;
    state.sd_import.pending = false;
    state.sd_import.invalid = false;
    tablo::g_state.set(state);
    tablo::ui_update(state);
    render_frames(5);

    tablo::ui_test_show_external();
    tablo::ui_update(state);
    render_frames(5);
    tablo::ui_test_open_external_service(0);
    render_frames(5);
    tablo::ui_test_edit_external_ip();
    render_frames(5);
    check(tablo::ui_test_external_modal_visible(),
          "external modal open before navigation");
    check(visible_top_layer_children() > 0,
          "external modal appears on lv_layer_top");
    tablo::ui_test_show_settings();
    render_frames(5);
    check(!tablo::ui_test_external_modal_visible(),
          "external modal closed by screen switch");
    check(visible_top_layer_children() == 0,
          "external modal removed from lv_layer_top");

    tablo::ui_test_show_external();
    tablo::ui_update(state);
    render_frames(5);
    tablo::ui_test_open_external_service(0);
    render_frames(5);
    tablo::ui_test_open_external_interval();
    render_frames(5);
    check(tablo::ui_test_external_interval_visible(),
          "external interval modal open before navigation");
    check(visible_top_layer_children() > 0,
          "external interval modal appears on lv_layer_top");
    tablo::ui_test_show_settings();
    render_frames(5);
    check(!tablo::ui_test_external_interval_visible(),
          "external interval modal closed by screen switch");
    check(visible_top_layer_children() == 0,
          "external interval modal removed from lv_layer_top");

    tablo::ui_test_show_options();
    tablo::ui_update(state);
    render_frames(5);
    tablo::ui_test_open_options_choice(0);
    render_frames(5);
    check(tablo::ui_test_options_choice_visible(),
          "options modal open before navigation");
    check(visible_top_layer_children() > 0,
          "options modal appears on lv_layer_top");
    tablo::ui_test_show_settings();
    render_frames(5);
    check(!tablo::ui_test_options_choice_visible(),
          "options modal closed by screen switch");
    check(visible_top_layer_children() == 0,
          "options modal removed from lv_layer_top");

    tablo::ui_test_show_options();
    tablo::ui_update(state);
    render_frames(5);
    tablo::ui_test_open_rotation_modal();
    render_frames(5);
    check(tablo::ui_test_rotation_modal_visible(),
          "options rotation modal open before navigation");
    check(visible_top_layer_children() > 0,
          "options rotation modal appears on lv_layer_top");
    tablo::ui_test_show_settings();
    render_frames(5);
    check(!tablo::ui_test_rotation_modal_visible(),
          "options rotation modal closed by screen switch");
    check(visible_top_layer_children() == 0,
          "options rotation modal removed from lv_layer_top");

    tablo::ui_test_show_wifi();
    tablo::ui_update(state);
    render_frames(5);
    tablo::ui_test_click_wifi_connect();
    render_frames(5);
    check(tablo::ui_test_wifi_password_visible(),
          "wifi password modal open before navigation");
    check(visible_top_layer_children() > 0,
          "wifi password modal appears on lv_layer_top");
    tablo::ui_test_show_settings();
    render_frames(5);
    check(!tablo::ui_test_wifi_password_visible(),
          "wifi password modal closed by screen switch");
    check(visible_top_layer_children() == 0,
          "wifi password modal removed from lv_layer_top");

    tablo::ui_test_show_schedule();
    tablo::ui_update(state);
    render_frames(5);
    tablo::ui_test_open_schedule_picker();
    render_frames(5);
    check(tablo::ui_test_schedule_picker_visible(),
          "schedule picker open before navigation");
    check(visible_top_layer_children() > 0,
          "schedule picker appears on lv_layer_top");
    tablo::ui_test_show_settings();
    render_frames(5);
    check(!tablo::ui_test_schedule_picker_visible(),
          "schedule picker closed by screen switch");
    check(visible_top_layer_children() == 0,
          "schedule picker hidden on lv_layer_top");

    tablo::ui_test_open_external_service(1);
    tablo::ui_update(state);
    render_frames(5);
    tablo::ui_test_service_edit_field(0);
    render_frames(5);
    check(tablo::ui_test_service_modal_visible(),
          "service modal open before navigation");
    check(visible_top_layer_children() > 0,
          "service modal appears on lv_layer_top");
    tablo::ui_test_show_settings();
    render_frames(5);
    check(!tablo::ui_test_service_modal_visible(),
          "service modal closed by screen switch");
    check(visible_top_layer_children() == 0,
          "service modal removed from lv_layer_top");

    tablo::ui_test_open_external_service(1);
    tablo::ui_update(state);
    render_frames(5);
    tablo::ui_test_service_open_interval();
    render_frames(5);
    check(tablo::ui_test_service_interval_visible(),
          "service interval modal open before navigation");
    check(visible_top_layer_children() > 0,
          "service interval modal appears on lv_layer_top");
    tablo::ui_test_show_settings();
    render_frames(5);
    check(!tablo::ui_test_service_interval_visible(),
          "service interval modal closed by screen switch");
    check(visible_top_layer_children() == 0,
          "service interval modal removed from lv_layer_top");

    tablo::ui_test_open_external_service(1);
    tablo::ui_update(state);
    render_frames(5);
    tablo::ui_test_service_open_containers();
    render_frames(5);
    check(tablo::ui_test_service_containers_visible(),
          "service containers modal open before navigation");
    check(visible_top_layer_children() > 0,
          "service containers modal appears on lv_layer_top");
    tablo::ui_test_show_settings();
    render_frames(5);
    check(!tablo::ui_test_service_containers_visible(),
          "service containers modal closed by screen switch");
    check(visible_top_layer_children() == 0,
          "service containers modal removed from lv_layer_top");
    tablo::ui_test_show_dashboard_page(0);
    tablo::ui_update(state);
    render_frames(5);
  }

  /* ----------------------------------------- docker checkbox check mark px */
  {
    const tablo::DisplayMode checkbox_modes[3] = {
        tablo::DisplayMode::Day, tablo::DisplayMode::Evening,
        tablo::DisplayMode::Night};
    for (int cm = 0; cm < 3; ++cm) {
      state = tablo::g_state.snapshot();
      state.display_mode = checkbox_modes[cm];
      state.night_mode = checkbox_modes[cm] == tablo::DisplayMode::Night;
      state.setup.active = false;
      state.sd_import.pending = false;
      state.sd_import.invalid = false;
      tablo::g_state.set(state);
      tablo::ui_update(state);
      render_frames(5);
      tablo::ui_test_open_external_service(1);
      tablo::ui_update(state);
      render_frames(5);
      tablo::ui_test_service_open_containers();
      render_frames(10);
      std::vector<lv_obj_t*> checkboxes;
      collect_visible_checkboxes(lv_layer_top(), checkboxes);
      check(!checkboxes.empty(), "docker checkbox found for mark test");
      if (!checkboxes.empty()) {
        lv_obj_t* checkbox = checkboxes[0];
        if (cm == 0) {
          if (lv_obj_has_state(checkbox, LV_STATE_CHECKED)) {
            tablo::ui_test_service_container_toggle(0);
            render_frames(5);
          }
          check(!lv_obj_has_state(checkbox, LV_STATE_CHECKED),
                "docker checkbox unchecked for baseline");
          const CheckboxMarkStats unchecked = checkbox_mark_pixels(checkbox);
          char baseline_ctx[128];
          std::snprintf(
              baseline_ctx, sizeof(baseline_ctx),
              "docker checkbox unchecked has zero mark pixels (mode 0, %d px)",
              unchecked.mark_px);
          check(unchecked.mark_px == 0, baseline_ctx);
        }
        if (!lv_obj_has_state(checkbox, LV_STATE_CHECKED)) {
          tablo::ui_test_service_container_toggle(0);
          render_frames(5);
        }
        check(lv_obj_has_state(checkbox, LV_STATE_CHECKED),
              "docker checkbox checked for mark test");
        if (cm == 0) dump_screen("docker-containers-modal-checked");
        const CheckboxMarkStats stats = checkbox_mark_pixels(checkbox);
        char ctx[128];
        std::snprintf(
            ctx, sizeof(ctx),
            "docker checkbox check mark pixels visible (mode %d, mark %d px, "
            "accent %d px)",
            cm, stats.mark_px, stats.accent_px);
        check(stats.mark_px > 4 && stats.accent_px > 0, ctx);
      }
      tablo::ui_test_service_containers_cancel();
      render_frames(5);
      check(visible_top_layer_children() == 0,
            "docker containers modal removed from lv_layer_top");
    }
    state = tablo::g_state.snapshot();
    state.display_mode = tablo::DisplayMode::Day;
    state.night_mode = false;
    tablo::g_state.set(state);
    tablo::ui_update(state);
    tablo::ui_test_show_dashboard_page(0);
    render_frames(10);
  }

  /* -------------------------------------------- local theme colour repaint */
  const tablo::DisplayMode saved_mode = tablo::ui::theme().mode;
  lv_obj_t* probe_screen = lv_obj_create(nullptr);
  lv_obj_t* probe = lv_obj_create(probe_screen);
  tablo::ui::set_text_role(probe, tablo::ui::UiColorRole::Accent);
  lv_obj_t* accent_bg_probe = lv_obj_create(probe_screen);
  tablo::ui::set_bg_role(accent_bg_probe,
                         tablo::ui::UiColorRole::AccentTint);
  lv_obj_t* aqi_orange_probe = lv_obj_create(probe_screen);
  tablo::ui::set_text_role(aqi_orange_probe,
                           tablo::ui::UiColorRole::AqiOrange);
  lv_obj_t* aqi_violet_probe = lv_obj_create(probe_screen);
  tablo::ui::set_text_role(aqi_violet_probe,
                           tablo::ui::UiColorRole::AqiViolet);
  lv_obj_t* overlay = lv_obj_create(probe_screen);
  lv_obj_set_style_bg_color(overlay, lv_color_black(), 0);

  const tablo::DisplayMode probe_modes[3] = {
      tablo::DisplayMode::Day, tablo::DisplayMode::Evening,
      tablo::DisplayMode::Night};
  lv_color_t day_accent_tint{};
  lv_color_t day_aqi_orange{};
  lv_color_t day_aqi_violet{};
  bool compared_day = false;
  for (int i = 0; i < 3; ++i) {
    tablo::ui::theme_apply(probe_modes[i]);
    const tablo::ui::Palette& p = tablo::ui::palette();
    const bool ok =
        lv_color_eq(lv_obj_get_style_text_color(probe, 0), p.accent) &&
        lv_color_eq(lv_obj_get_style_bg_color(accent_bg_probe, 0),
                    p.accent_tint) &&
        lv_color_eq(lv_obj_get_style_text_color(aqi_orange_probe, 0),
                    p.aqi_orange) &&
        lv_color_eq(lv_obj_get_style_text_color(aqi_violet_probe, 0),
                    p.aqi_violet);
    char ctx[64];
    std::snprintf(ctx, sizeof(ctx), "theme roles follow mode %d", i);
    check(ok, ctx);
    if (i == 0) {
      day_accent_tint = lv_obj_get_style_bg_color(accent_bg_probe, 0);
      day_aqi_orange = lv_obj_get_style_text_color(aqi_orange_probe, 0);
      day_aqi_violet = lv_obj_get_style_text_color(aqi_violet_probe, 0);
      compared_day = true;
    } else if (compared_day) {
      const bool changed =
          !lv_color_eq(lv_obj_get_style_bg_color(accent_bg_probe, 0),
                       day_accent_tint) &&
          !lv_color_eq(lv_obj_get_style_text_color(aqi_orange_probe, 0),
                       day_aqi_orange) &&
          !lv_color_eq(lv_obj_get_style_text_color(aqi_violet_probe, 0),
                       day_aqi_violet);
      std::snprintf(ctx, sizeof(ctx), "theme roles change in mode %d", i);
      check(changed, ctx);
    }
    if (i == 2) {
      check(lv_color_eq(lv_obj_get_style_bg_color(overlay, 0),
                        lv_color_black()),
            "black overlay stays black after theme switch");
    }
  }
  lv_obj_delete(probe_screen);
  tablo::ui::theme_apply(saved_mode);

  check(tablo::ui_home_page_count() == 4, "home has four pages");

  /* Value + unit: 3 px gap and baseline lift for the smaller unit font. */
  lv_obj_t* unit_screen = lv_obj_create(nullptr);
  lv_obj_t* unit_value = nullptr;
  lv_obj_t* unit_label = nullptr;
  lv_obj_t* metric_row = tablo::ui::make_value_unit(
      unit_screen, &unit_value, &unit_label, "64", "мс",
      tablo::ui::UiValueScale::Metric);
  check(lv_obj_get_style_pad_column(metric_row, 0) == 3,
        "metric value-unit gap is 3 px");
  check(lv_obj_get_style_pad_bottom(unit_label, 0) == 4,
        "metric unit baseline offset is 4 px");
  lv_obj_t* percent_row = tablo::ui::make_value_unit(
      unit_screen, &unit_value, &unit_label, "64", "%",
      tablo::ui::UiValueScale::Metric);
  check(lv_obj_get_style_pad_column(percent_row, 0) == 0,
        "percent unit has no extra gap");
  lv_obj_t* body_row = tablo::ui::make_value_unit(
      unit_screen, &unit_value, &unit_label, "2", "КБ/с",
      tablo::ui::UiValueScale::Body);
  check(lv_obj_get_style_pad_column(body_row, 0) == 3,
        "body value-unit gap is 3 px");
  check(lv_obj_get_style_pad_bottom(unit_label, 0) == 2,
        "body unit baseline offset is 2 px");
  lv_obj_t* hero_row = tablo::ui::make_value_unit(
      unit_screen, &unit_value, &unit_label, "4.2", "МБ/с",
      tablo::ui::UiValueScale::Hero);
  check(lv_obj_get_style_pad_column(hero_row, 0) == 3,
        "hero value-unit gap is 3 px");
  check(lv_obj_get_style_pad_bottom(unit_label, 0) == 5,
        "hero unit baseline offset is 5 px");
  lv_obj_delete(unit_screen);

  check(g_errors == 0, "no UI errors");
  std::printf("UI smoke test: %s (%d flushes)\n",
              g_errors == 0 ? "OK" : "FAILED", g_flush_count);
  return g_errors == 0 ? 0 : 1;
}
