#include "dashboard_network.h"

#include <cstdio>
#include <cstring>

#include "core/opencode_status.h"
#include "theme.h"
#include "ui_theme.h"
#include "widgets.h"

namespace tablo {
namespace ui {
namespace {
constexpr int32_t kColumnPct = 48;
constexpr int32_t kCompactCardPad = 12;
constexpr int32_t kDockerStateMaxWidth = 78;
constexpr int32_t kNetCardHeight = 128;
constexpr int32_t kOpenCodePeakPadH = 12;
constexpr int32_t kOpenCodePeakPadV = 6;
constexpr int32_t kTxActiveMaxWidth = 230;
constexpr int32_t kTxRightWidth = 210;
constexpr int32_t kTxBarTopGap = 2;
constexpr int32_t kUsageLabelWidth = 32;
constexpr int32_t kUsageRowGap = 14;
constexpr int32_t kUsageTopGap = 6;
constexpr int32_t kUsageValueWidth = 56;


lv_obj_t* add_card(lv_obj_t* parent) {
  lv_obj_t* card = make_flex_card(parent);
  lv_obj_set_width(card, LV_PCT(100));
  lv_obj_set_flex_grow(card, 1);
  return card;
}

UiColorRole connection_color(bool enabled, bool configured, bool online,
                            bool valid) {
  if (!enabled || !configured) return UiColorRole::Muted;
  if (online) return UiColorRole::Green;
  return valid ? UiColorRole::Amber : UiColorRole::Red;
}

void update_connection_status(lv_obj_t* label, lv_obj_t* dot, bool enabled,
                              bool configured, bool online, bool valid,
                              uint32_t uptime_s, uint32_t updated_uptime_s) {
  char stale[32] = {};
  UiColorRole role = connection_color(enabled, configured, online, valid);
  const char* text = "Нет данных";
  if (!enabled) {
    text = "Выключено";
    role = UiColorRole::Muted;
  } else if (!configured) {
    text = "Не настроено";
    role = UiColorRole::Muted;
  } else if (valid && format_freshness(uptime_s, updated_uptime_s, stale,
                                       sizeof(stale))) {
    text = stale;
    role = UiColorRole::Amber;
  } else if (online) {
    text = "Онлайн";
    role = UiColorRole::Green;
  } else if (valid) {
    text = "Нет связи";
  }
  set_label_text_safe(label, text);
  set_text_role_if_changed(label, role);
  set_bg_role_if_changed(dot, role);
}

UiColorRole container_color(const char* state) {
  if (state == nullptr) return UiColorRole::Muted;
  if (std::strcmp(state, "running") == 0 || std::strcmp(state, "up") == 0) {
    return UiColorRole::Green;
  }
  if (std::strcmp(state, "paused") == 0) return UiColorRole::Amber;
  return UiColorRole::Red;
}

bool container_failed(const char* state) {
  if (state == nullptr || state[0] == '\0' || state[0] == '-') return false;
  return std::strcmp(state, "running") != 0 && std::strcmp(state, "up") != 0;
}

UiColorRole component_status_color(const char* status) {
  if (status == nullptr) return UiColorRole::Muted;
  if (std::strcmp(status, "operational") == 0) return UiColorRole::Green;
  if (std::strcmp(status, "degraded") == 0) return UiColorRole::Amber;
  if (std::strcmp(status, "outage") == 0 ||
      std::strcmp(status, "partial_outage") == 0) {
    return UiColorRole::Red;
  }
  return UiColorRole::Muted;
}

const char* visible_overall_status(const OpenCodeInfo& info) {
  bool degraded = false;
  bool unknown = false;
  for (size_t i = 0; i < kOpenCodeComponentCount; ++i) {
    const char* status = info.components[i];
    if (std::strcmp(status, "outage") == 0 ||
        std::strcmp(status, "partial_outage") == 0) {
      return "outage";
    }
    if (std::strcmp(status, "degraded") == 0) {
      degraded = true;
    } else if (std::strcmp(status, "operational") != 0) {
      unknown = true;
    }
  }
  if (degraded) return "degraded";
  if (unknown) return "unknown";
  return "operational";
}

/* UI_STYLEGUIDE.md: warning above 70%, critical above 85%. */
UiColorRole usage_color(uint8_t percent) {
  if (percent >= 85U) return UiColorRole::Red;
  if (percent >= 70U) return UiColorRole::Amber;
  return UiColorRole::Green;
}

void format_ping_value(const PingInfo& ping, char* out, size_t out_size) {
  if (ping.configured && ping.online) {
    std::snprintf(out, out_size, "%u", static_cast<unsigned>(ping.ms));
  } else {
    std::snprintf(out, out_size, "-");
  }
}

void format_speed_parts(uint32_t bytes_per_second, char* value, size_t value_cap,
                        const char** unit) {
  if (bytes_per_second >= 1000000U) {
    const uint32_t tenths = (bytes_per_second + 50000U) / 100000U;
    std::snprintf(value, value_cap, "%u,%u",
                  static_cast<unsigned>(tenths / 10U),
                  static_cast<unsigned>(tenths % 10U));
    *unit = "МБ/с";
  } else if (bytes_per_second >= 1000U) {
    const uint32_t kbps = (bytes_per_second + 500U) / 1000U;
    std::snprintf(value, value_cap, "%u", static_cast<unsigned>(kbps));
    *unit = "КБ/с";
  } else {
    std::snprintf(value, value_cap, "%u",
                  static_cast<unsigned>(bytes_per_second));
    *unit = "Б/с";
  }
}

void format_gb(uint64_t bytes, char* out, size_t out_size) {
  if (bytes == 0) {
    std::snprintf(out, out_size, "-");
    return;
  }
  const uint64_t tenths = (bytes + 50000000ULL) / 100000000ULL;
  std::snprintf(out, out_size, "%llu,%llu",
                static_cast<unsigned long long>(tenths / 10ULL),
                static_cast<unsigned long long>(tenths % 10ULL));
}

/* ----------------------------------------------------------------- cards */

void create_net_card(DashboardNetwork& d, lv_obj_t* parent) {
  lv_obj_t* card = add_card(parent);
  lv_obj_set_style_pad_row(card, UI_GAP, 0);
  lv_obj_t* head = ui_card_header_block(card, UI_GAP);
  lv_obj_t* header = ui_card_header_row(head);
  make_card_title(header, "СЕТЬ");
  lv_obj_t* status = ui_card_status_cluster(header);
  d.net_state = ui_card_status_label(status, "Офлайн");
  set_text_role(d.net_state, UiColorRole::Red);
  d.net_dot =
      make_status_dot_sized(status, UiColorRole::Muted, UI_DOT_SMALL);
  if (!d.full_width) lv_obj_add_flag(d.net_state, LV_OBJ_FLAG_HIDDEN);
  ui_divider(head);

  lv_obj_t* metrics = make_flex_row(card, UI_GAP);
  lv_obj_set_flex_align(metrics, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_START,
                        LV_FLEX_ALIGN_START);
  lv_obj_set_width(metrics, LV_PCT(100));
  ui_metric_item(metrics, "GW", "мс", &d.net_gw, 1);
  ui_metric_divider(metrics);
  ui_metric_item(metrics, "VPS", "мс", &d.net_vps, 1);
  ui_metric_divider(metrics);
  ui_metric_item(metrics, "DNS", "мс", &d.net_dns, 1);
}

void create_opencode_card(DashboardNetwork& d, lv_obj_t* parent) {
  lv_obj_t* card = add_card(parent);
  lv_obj_set_style_pad_row(card, UI_GAP, 0);
  lv_obj_t* head = ui_card_header_block(card, UI_GAP);
  lv_obj_t* header = ui_card_header_row(head);
  make_card_title(header, "OPENCODE");
  lv_obj_t* status = ui_card_status_cluster(header);
  d.opencode_overall = ui_card_status_label(status, "Нет данных");
  if (!d.full_width) lv_obj_add_flag(d.opencode_overall, LV_OBJ_FLAG_HIDDEN);
  d.opencode_dot =
      make_status_dot_sized(status, UiColorRole::Muted, UI_DOT_SMALL);
  ui_divider(head);

  lv_obj_t* components = make_flex_row(card, UI_GAP);
  lv_obj_set_flex_align(components, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER,
                        LV_FLEX_ALIGN_START);
  static const char* const kNames[kOpenCodeComponentCount] = {"API", "GO"};
  for (size_t i = 0; i < kOpenCodeComponentCount; ++i) {
    lv_obj_t* row = make_flex_row(components, UI_GAP_INLINE);
    lv_obj_set_width(row, LV_SIZE_CONTENT);
    d.opencode_rows[i].dot =
        make_status_dot_sized(row, UiColorRole::Muted, UI_DOT_SMALL);
    d.opencode_rows[i].name = make_label(row, kNames[i], nullptr);
    lv_obj_set_style_text_font(d.opencode_rows[i].name, UI_FONT_BODY, 0);
    set_text_role(d.opencode_rows[i].name, UiColorRole::Muted);
  }
  ui_spacer(components);
  d.opencode_peak = make_pill(components, "PEAK x2", UiColorRole::Amber,
                              UiColorRole::AmberTint, &d.opencode_peak_label);
  lv_obj_set_style_radius(d.opencode_peak, UI_RADIUS_FULL, 0);
  lv_obj_set_style_pad_hor(d.opencode_peak, kOpenCodePeakPadH, 0);
  lv_obj_set_style_pad_ver(d.opencode_peak, kOpenCodePeakPadV, 0);
  lv_obj_add_flag(d.opencode_peak, LV_OBJ_FLAG_HIDDEN);

  lv_obj_t* usage = make_flex_column(card, kUsageRowGap);
  lv_obj_set_width(usage, LV_PCT(100));
  lv_obj_set_height(usage, 0);
  lv_obj_set_flex_grow(usage, 1);
  lv_obj_set_style_pad_top(usage, kUsageTopGap, 0);
  lv_obj_set_style_pad_bottom(usage, kUsageTopGap, 0);
  lv_obj_set_flex_align(usage, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_START,
                        LV_FLEX_ALIGN_START);
  static const char* const kUsageNames[kOpenCodeUsageMeterCount] = {
      "5ч", "Нед", "Мес"};
  for (size_t i = 0; i < kOpenCodeUsageMeterCount; ++i) {
    lv_obj_t* row = make_flex_row(usage, UI_GAP);
    lv_obj_set_flex_align(row, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER,
                          LV_FLEX_ALIGN_START);
    lv_obj_t* label = make_caption(row, kUsageNames[i]);
    lv_obj_set_width(label, kUsageLabelWidth);
    d.opencode_usage[i].bar = make_progress_bar(row, UiColorRole::Green);
    lv_obj_set_height(d.opencode_usage[i].bar, UI_BAR_H);
    lv_obj_set_width(d.opencode_usage[i].bar, 0);
    lv_obj_set_flex_grow(d.opencode_usage[i].bar, 1);
    d.opencode_usage[i].pct = make_label(row, "-", nullptr);
    lv_obj_set_style_text_font(d.opencode_usage[i].pct, UI_FONT_BODY, 0);
    set_text_role(d.opencode_usage[i].pct, UiColorRole::Text);
    lv_obj_set_size(d.opencode_usage[i].pct, kUsageValueWidth,
                    LV_SIZE_CONTENT);
    lv_obj_set_style_text_align(d.opencode_usage[i].pct, LV_TEXT_ALIGN_RIGHT, 0);
    lv_label_set_long_mode(d.opencode_usage[i].pct, LV_LABEL_LONG_MODE_DOTS);
  }

}

void create_docker_card(DashboardNetwork& d, lv_obj_t* parent) {
  lv_obj_t* card = add_card(parent);
  lv_obj_set_style_pad_row(card, UI_GAP, 0);
  lv_obj_set_style_pad_bottom(card, UI_GAP, 0);

  lv_obj_t* head = ui_card_header_block(card, UI_GAP);
  lv_obj_t* header = ui_card_header_row(head);
  make_card_title(header, "DOCKER");
  lv_obj_t* status = ui_card_status_cluster(header);
  d.docker_state = ui_card_status_label(status, "Нет данных");
  if (!d.full_width) lv_obj_add_flag(d.docker_state, LV_OBJ_FLAG_HIDDEN);
  d.docker_dot =
      make_status_dot_sized(status, UiColorRole::Muted, UI_DOT_SMALL);
  ui_divider(head);

  lv_obj_t* columns = make_flex_row(card, UI_GAP);
  lv_obj_set_flex_grow(columns, 1);
  lv_obj_set_width(columns, LV_PCT(100));
  lv_obj_set_flex_align(columns, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_START,
                        LV_FLEX_ALIGN_START);

  lv_obj_t* col[2] = {make_flex_column(columns, UI_GAP),
                      make_flex_column(columns, UI_GAP)};
  const lv_obj_t* cols = d.full_width ? col[1] : nullptr;
  lv_obj_set_width(col[0],
                   d.full_width ? LV_PCT(kColumnPct) : LV_PCT(100));
  lv_obj_set_height(col[0], LV_PCT(100));
  lv_obj_set_flex_align(col[0], LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_START,
                        LV_FLEX_ALIGN_START);
  if (cols != nullptr) {
    lv_obj_set_width(col[1], LV_PCT(kColumnPct));
    lv_obj_set_height(col[1], LV_PCT(100));
    lv_obj_set_flex_align(col[1], LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_START,
                          LV_FLEX_ALIGN_START);
  }

  for (size_t i = 0; i < kMaxDockerContainers; ++i) {
    lv_obj_t* target = d.full_width ? col[i % 2] : col[0];
    lv_obj_t* row = make_flex_row(target, UI_GAP_INLINE);
    lv_obj_set_width(row, LV_PCT(100));
    DockerRowWidgets& widgets = d.docker_rows[i];
    widgets.dot =
        make_status_dot_sized(row, UiColorRole::Muted, UI_DOT_SMALL);
    widgets.name = make_label(row, "-", nullptr);
    lv_obj_set_style_text_font(widgets.name, UI_FONT_BODY, 0);
    set_text_role(widgets.name, UiColorRole::Text);
    lv_obj_set_width(widgets.name, 0);
    lv_obj_set_flex_grow(widgets.name, 1);
    lv_label_set_long_mode(widgets.name, LV_LABEL_LONG_MODE_DOTS);

    widgets.state_pill = make_pill(row, "", UiColorRole::Amber,
                                   UiColorRole::AmberTint, &widgets.state);
    lv_obj_set_style_max_width(widgets.state, kDockerStateMaxWidth, 0);
    lv_label_set_long_mode(widgets.state, LV_LABEL_LONG_MODE_DOTS);
    lv_obj_add_flag(widgets.state_pill, LV_OBJ_FLAG_HIDDEN);
  }

  d.docker_resources = make_label(card, "", nullptr);
  lv_obj_set_style_text_font(d.docker_resources, UI_FONT_CAPTION, 0);
  set_text_role(d.docker_resources, UiColorRole::Muted);
  lv_obj_set_size(d.docker_resources, LV_PCT(100), UI_CAPTION_LINE_H);
  lv_label_set_long_mode(d.docker_resources, LV_LABEL_LONG_MODE_DOTS);
}

void create_tx_card(DashboardNetwork& d, lv_obj_t* parent) {
  lv_obj_t* card = add_card(parent);
  lv_obj_set_style_pad_bottom(card, UI_GAP, 0);
  lv_obj_t* head = ui_card_header_block(card, UI_GAP_INLINE);
  lv_obj_t* header = ui_card_header_row(head);
  make_card_title(header, "TRANSMISSION");
  lv_obj_t* status = ui_card_status_cluster(header);
  d.tx_state = ui_card_status_label(status, "Нет данных");
  if (!d.full_width) lv_obj_add_flag(d.tx_state, LV_OBJ_FLAG_HIDDEN);
  d.tx_dot = make_status_dot_sized(status, UiColorRole::Muted, UI_DOT_SMALL);
  ui_divider(head);

  lv_obj_t* hero = make_flex_row(card, UI_GAP);
  lv_obj_set_flex_align(hero, LV_FLEX_ALIGN_SPACE_BETWEEN, LV_FLEX_ALIGN_END,
                        LV_FLEX_ALIGN_START);
  make_value_unit(hero, &d.tx_down, &d.tx_down_unit, "--", "",
                  UiValueScale::Hero);

  lv_obj_t* hero_right = make_flex_column(hero, UI_GAP_INLINE);
  lv_obj_set_size(hero_right, kTxRightWidth, LV_SIZE_CONTENT);
  lv_obj_set_flex_align(hero_right, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_END,
                        LV_FLEX_ALIGN_START);
  d.tx_hero_right = hero_right;
  if (!d.full_width) lv_obj_add_flag(hero_right, LV_OBJ_FLAG_HIDDEN);

  lv_obj_t* speed = make_flex_row(hero_right, UI_GAP_INLINE);
  lv_obj_set_size(speed, LV_PCT(100), LV_SIZE_CONTENT);
  lv_obj_set_flex_align(speed, LV_FLEX_ALIGN_END, LV_FLEX_ALIGN_END,
                        LV_FLEX_ALIGN_START);
  d.tx_up = make_label(speed, "↑", nullptr);
  lv_obj_set_style_text_font(d.tx_up, UI_FONT_BODY, 0);
  set_text_role(d.tx_up, UiColorRole::Muted);
  lv_obj_set_style_pad_bottom(d.tx_up, UI_UNIT_BASELINE_BODY, 0);
  lv_obj_set_size(d.tx_up, LV_SIZE_CONTENT, LV_SIZE_CONTENT);
  make_value_unit(speed, &d.tx_up_value, &d.tx_up_unit, "--", "",
                  UiValueScale::Body);

  d.tx_active = make_label(hero_right, "Активных - · Очередь -", nullptr);
  lv_obj_set_style_text_font(d.tx_active, UI_FONT_BODY, 0);
  set_text_role(d.tx_active, UiColorRole::Muted);
  lv_obj_set_size(d.tx_active, LV_PCT(100), UI_BODY_LINE_H);
  lv_obj_set_style_max_width(d.tx_active, kTxActiveMaxWidth, 0);
  lv_obj_set_style_text_align(d.tx_active, LV_TEXT_ALIGN_RIGHT, 0);
  lv_label_set_long_mode(d.tx_active, LV_LABEL_LONG_MODE_DOTS);

  ui_spacer(card);

  d.tx_name = make_label(card, "Нет данных", nullptr);
  lv_obj_set_style_text_font(d.tx_name, UI_FONT_BODY, 0);
  set_text_role(d.tx_name, UiColorRole::Text);
  lv_obj_set_width(d.tx_name, LV_PCT(100));
  lv_label_set_long_mode(d.tx_name, LV_LABEL_LONG_MODE_DOTS);

  d.tx_bar = make_progress_bar(card, UiColorRole::Accent);
  lv_obj_set_width(d.tx_bar, LV_PCT(100));
  lv_obj_set_style_margin_top(d.tx_bar, kTxBarTopGap, 0);
  d.tx_progress = make_label(card, "- из - ГБ", nullptr);
  lv_obj_set_style_text_font(d.tx_progress, UI_FONT_CAPTION, 0);
  set_text_role(d.tx_progress, UiColorRole::Muted);
  lv_obj_set_width(d.tx_progress, LV_PCT(100));
  lv_label_set_long_mode(d.tx_progress, LV_LABEL_LONG_MODE_DOTS);
  if (!d.full_width) lv_obj_add_flag(d.tx_progress, LV_OBJ_FLAG_HIDDEN);
}

/* ---------------------------------------------------------------- helpers */
void add_network_page_card(DashboardNetwork& d, lv_obj_t* parent, int kind) {
  switch (kind) {
    case 0:
      create_net_card(d, parent);
      break;
    case 1:
      create_opencode_card(d, parent);
      break;
    case 2:
      create_tx_card(d, parent);
      break;
    default:
      create_docker_card(d, parent);
      break;
  }
}

}  // namespace

void dashboard_network_create(DashboardNetwork& d, const NetworkLayout& layout,
                              lv_event_cb_t version_cb, lv_event_cb_t menu_cb) {
  lv_obj_t* scr = ui_screen();
  d.screen = scr;

  ui_header_main(d.status, scr, menu_cb, version_cb);

  lv_obj_t* content = make_flex_column(scr, UI_GAP);
  lv_obj_set_width(content, LV_PCT(100));
  lv_obj_set_flex_grow(content, 1);

  const CardRect* rects[4] = {&layout.net, &layout.opencode, &layout.tx,
                              &layout.docker};
  bool present[4] = {false, false, false, false};
  int count = 0;
  for (int i = 0; i < 4; ++i) {
    present[i] = rects[i]->w > 0 && rects[i]->h > 0;
    if (present[i]) ++count;
    d.has_net = d.has_net || (i == 0 && present[i]);
    d.has_opencode = d.has_opencode || (i == 1 && present[i]);
    d.has_tx = d.has_tx || (i == 2 && present[i]);
    d.has_docker = d.has_docker || (i == 3 && present[i]);
  }

  d.full_width = false;
  for (int i = 0; i < 4; ++i) {
    if (present[i] && rects[i]->w >= 380) d.full_width = true;
  }

  if (count == 4) {
    lv_obj_t* top = make_flex_row(content, UI_GAP);
    lv_obj_set_flex_grow(top, 1);
    lv_obj_set_width(top, LV_PCT(100));
    add_network_page_card(d, top, 0);
    add_network_page_card(d, top, 1);
    lv_obj_t* bottom = make_flex_row(content, UI_GAP);
    lv_obj_set_flex_grow(bottom, 1);
    lv_obj_set_width(bottom, LV_PCT(100));
    add_network_page_card(d, bottom, 2);
    add_network_page_card(d, bottom, 3);
    lv_obj_t* rows[2] = {top, bottom};
    for (lv_obj_t* row : rows) {
      const uint32_t kids = lv_obj_get_child_count(row);
      for (uint32_t k = 0; k < kids; ++k) {
        lv_obj_set_width(lv_obj_get_child(row, k), LV_PCT(kColumnPct));
        lv_obj_set_height(lv_obj_get_child(row, k), LV_PCT(100));
      }
    }
  } else if (count == 2) {
    int first = -1;
    int second = -1;
    for (int i = 0; i < 4; ++i) {
      if (!present[i]) continue;
      if (first < 0) first = i;
      else second = i;
    }
    const bool stacked = rects[first]->w >= 380 && rects[second]->w >= 380;
    if (stacked) {
      add_network_page_card(d, content, first);
      add_network_page_card(d, content, second);
      if (first == 0 && second == 1) {
        lv_obj_t* net_card = lv_obj_get_child(content, 0);
        lv_obj_set_flex_grow(net_card, 0);
        lv_obj_set_height(net_card, kNetCardHeight);
        lv_obj_set_style_pad_ver(net_card, kCompactCardPad, 0);
        lv_obj_set_style_pad_hor(net_card, UI_CARD_PAD, 0);
      }
    } else {
      lv_obj_t* row = make_flex_row(content, UI_GAP);
      lv_obj_set_flex_grow(row, 1);
      lv_obj_set_width(row, LV_PCT(100));
      add_network_page_card(d, row, first);
      add_network_page_card(d, row, second);
      const uint32_t kids = lv_obj_get_child_count(row);
      for (uint32_t k = 0; k < kids; ++k) {
        lv_obj_set_width(lv_obj_get_child(row, k), LV_PCT(kColumnPct));
        lv_obj_set_height(lv_obj_get_child(row, k), LV_PCT(100));
      }
    }
  } else {
    for (int i = 0; i < 4; ++i) {
      if (present[i]) add_network_page_card(d, content, i);
    }
  }
}

void dashboard_network_update(DashboardNetwork& d, const AppState& state) {
  status_bar_update(d.status, state);
  char buffer[96];

  if (d.has_net) {
    const PingInfo& gw = state.pings[kPingGateway];
    const PingInfo& vps = state.pings[kPingVps];
    const PingInfo& dns = state.pings[kPingDns];
    const bool dns_ok = dns.online || !dns.configured;
    const bool online = state.wifi_connected && dns_ok;

    set_label_text(d.net_state, online ? "Онлайн" : "Офлайн");
    const UiColorRole net_role = online ? UiColorRole::Green : UiColorRole::Red;
    set_text_role_if_changed(d.net_state, net_role);
    set_bg_role_if_changed(d.net_dot, net_role);

    format_ping_value(gw, buffer, sizeof(buffer));
    set_label_text(d.net_gw, buffer);
    format_ping_value(vps, buffer, sizeof(buffer));
    set_label_text(d.net_vps, buffer);
    format_ping_value(dns, buffer, sizeof(buffer));
    set_label_text(d.net_dns, buffer);
  }

  if (d.has_docker) {
    const DockerInfo& docker = state.docker;
    update_connection_status(d.docker_state, d.docker_dot, docker.enabled,
                             docker.configured, docker.online, docker.valid,
                             state.uptime_s, docker.updated_uptime_s);

    for (size_t i = 0; i < kMaxDockerContainers; ++i) {
      DockerRowWidgets& row = d.docker_rows[i];
      const bool slot = i < docker.count;
      const bool present = slot && docker.containers[i].name[0] != '\0';
      if (!slot) {
        lv_obj_add_flag(row.dot, LV_OBJ_FLAG_HIDDEN);
        lv_obj_add_flag(row.name, LV_OBJ_FLAG_HIDDEN);
        lv_obj_add_flag(row.state_pill, LV_OBJ_FLAG_HIDDEN);
        continue;
      }
      lv_obj_remove_flag(row.dot, LV_OBJ_FLAG_HIDDEN);
      lv_obj_remove_flag(row.name, LV_OBJ_FLAG_HIDDEN);
      set_label_text_safe(row.name,
                          present ? docker.containers[i].name : "-");
      const char* container_state = docker.containers[i].state[0] != '\0'
                                        ? docker.containers[i].state
                                        : "-";
      const UiColorRole color = container_color(container_state);
      set_bg_role_if_changed(row.dot, color);
      if (container_failed(container_state)) {
        lv_obj_remove_flag(row.state_pill, LV_OBJ_FLAG_HIDDEN);
        set_label_text_safe(row.state, container_state);
        set_text_role_if_changed(row.state, color);
        set_bg_role_if_changed(row.state_pill, tint_role(color));
      } else {
        lv_obj_add_flag(row.state_pill, LV_OBJ_FLAG_HIDDEN);
      }
    }

    if (docker.resources_valid) {
      std::snprintf(buffer, sizeof(buffer), "CPU %u%% · RAM %u%%",
                    static_cast<unsigned>(docker.cpu_pct),
                    static_cast<unsigned>(docker.ram_pct));
    } else {
      std::snprintf(buffer, sizeof(buffer), "CPU - · RAM -");
    }
    set_label_text(d.docker_resources, buffer);
  }

  if (d.has_tx) {
    const TransmissionInfo& tx = state.transmission;
    update_connection_status(d.tx_state, d.tx_dot, tx.enabled, tx.configured,
                             tx.online, tx.valid, state.uptime_s,
                             tx.updated_uptime_s);

    if (tx.valid) {
      char value[24] = {};
      const char* unit = "";
      format_speed_parts(tx.down_bps, value, sizeof(value), &unit);
      set_label_text(d.tx_down, value);
      set_label_text(d.tx_down_unit, unit);

      format_speed_parts(tx.up_bps, value, sizeof(value), &unit);
      set_label_text(d.tx_up_value, value);
      set_label_text(d.tx_up_unit, unit);

      std::snprintf(buffer, sizeof(buffer), "Активных %u · Очередь %u",
                    static_cast<unsigned>(tx.active),
                    static_cast<unsigned>(tx.queued));
      set_label_text(d.tx_active, buffer);

      if (tx.torrent_valid) {
        set_label_text_safe(d.tx_name,
                            tx.torrent_name[0] != '\0' ? tx.torrent_name : "-");
      } else {
        set_label_text(d.tx_name, "Нет активных");
      }

      const uint8_t progress = tx.progress_pct > 100 ? 100 : tx.progress_pct;
      lv_bar_set_value(d.tx_bar, progress, LV_ANIM_OFF);

      if (tx.total_bytes > 0) {
        char downloaded[24] = {};
        char total[24] = {};
        format_gb(tx.downloaded_bytes, downloaded, sizeof(downloaded));
        format_gb(tx.total_bytes, total, sizeof(total));
        if (d.full_width) {
          std::snprintf(buffer, sizeof(buffer), "%u%% · %s из %s ГБ",
                        static_cast<unsigned>(progress), downloaded, total);
        } else {
          std::snprintf(buffer, sizeof(buffer), "%s из %s ГБ", downloaded,
                        total);
        }
      } else {
        if (d.full_width) {
          std::snprintf(buffer, sizeof(buffer), "%u%% · - из - ГБ",
                        static_cast<unsigned>(progress));
        } else {
          std::snprintf(buffer, sizeof(buffer), "- из - ГБ");
        }
      }
      set_label_text(d.tx_progress, buffer);
    } else {
      set_label_text(d.tx_down, "-");
      set_label_text(d.tx_down_unit, "");
      set_label_text(d.tx_up_value, "--");
      set_label_text(d.tx_up_unit, "");
      set_label_text(d.tx_active, "Активных - · Очередь -");
      set_label_text_safe(d.tx_name,
                          tx.status[0] != '\0' ? tx.status : "Нет данных");
      lv_bar_set_value(d.tx_bar, 0, LV_ANIM_OFF);
      set_label_text(d.tx_progress, "- из - ГБ");
    }
  }

  if (d.has_opencode) {
    const OpenCodeInfo& opencode = state.opencode;
    const bool valid = opencode.valid;
    const char* overall_status =
        valid ? visible_overall_status(opencode) : "unknown";
    UiColorRole color = connection_color(opencode.enabled, opencode.configured,
                                         opencode.online, opencode.valid);
    if (valid) {
      color = (!opencode.online || opencode.stale)
                  ? UiColorRole::Amber
                  : component_status_color(overall_status);
    }

    const char* overall_text = "Нет данных";
    if (valid) {
      if (opencode.stale) {
        overall_text = "Устарело";
      } else if (std::strcmp(overall_status, "operational") == 0) {
        overall_text = "Работает";
      } else if (std::strcmp(overall_status, "degraded") == 0) {
        overall_text = "Сбои";
      } else if (std::strcmp(overall_status, "outage") == 0) {
        overall_text = "Сбой";
      } else {
        overall_text = "Неизвестно";
      }
    }
    char stale_buffer[32] = {};
    if (valid && format_freshness(state.uptime_s, opencode.updated_uptime_s,
                                  stale_buffer, sizeof(stale_buffer))) {
      overall_text = stale_buffer;
      color = UiColorRole::Amber;
    }
    set_bg_role_if_changed(d.opencode_dot, color);
    set_label_text_safe(d.opencode_overall, overall_text);
    set_text_role_if_changed(d.opencode_overall, color);

    for (size_t i = 0; i < kOpenCodeComponentCount; ++i) {
      const char* status = valid ? opencode.components[i] : "unknown";
      set_bg_role_if_changed(d.opencode_rows[i].dot,
                             component_status_color(status));
    }

    if (d.opencode_peak != nullptr) {
      const bool peak = d.full_width && valid && opencode.peak &&
                        opencode.online && !opencode.stale;
      if (peak) {
        lv_obj_remove_flag(d.opencode_peak, LV_OBJ_FLAG_HIDDEN);
      } else {
        lv_obj_add_flag(d.opencode_peak, LV_OBJ_FLAG_HIDDEN);
      }
    }

    for (size_t i = 0; i < kOpenCodeUsageMeterCount; ++i) {
      auto& row = d.opencode_usage[i];
      const OpenCodeUsageMeter& meter = opencode.usage[i];
      const bool show = valid && meter.valid;
      const uint8_t remaining = show ? meter.remaining_pct : 0;
      const uint8_t used = show ? opencode_used_percent(remaining) : 0;
      const UiColorRole meter_role = show ? usage_color(used)
                                          : UiColorRole::Muted;
      set_bg_role_if_changed(row.bar, UiColorRole::PanelAlt, LV_PART_MAIN);
      set_bg_role_if_changed(row.bar, meter_role, LV_PART_INDICATOR);
      lv_bar_set_value(row.bar, used, LV_ANIM_OFF);
      if (show) {
        std::snprintf(buffer, sizeof(buffer), "%u%%",
                      static_cast<unsigned>(used));
        set_label_text(row.pct, buffer);
        set_text_role_if_changed(row.pct, meter_role);
      } else {
        set_label_text(row.pct, "-");
        set_text_role_if_changed(row.pct, UiColorRole::Muted);
      }
    }
  }
}

}  // namespace ui
}  // namespace tablo
