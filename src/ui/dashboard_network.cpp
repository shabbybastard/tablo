#include "dashboard_network.h"

#include <cstdio>
#include <cstring>

#include "core/opencode_status.h"
#include "theme.h"
#include "widgets.h"

namespace tablo {
namespace ui {
namespace {

constexpr int kCardW = 222;
constexpr int kCardH = 206;
constexpr int kCardX1 = 12;
constexpr int kCardX2 = 246;
constexpr int kCardY1 = 48;
constexpr int kCardY2 = 266;

void set_long_label(lv_obj_t* label, int32_t width, int32_t height,
                    lv_label_long_mode_t mode,
                    lv_text_align_t align = LV_TEXT_ALIGN_LEFT) {
  lv_obj_set_size(label, width, height);
  lv_label_set_long_mode(label, mode);
  lv_obj_set_style_text_align(label, align, 0);
}

lv_obj_t* make_caption(lv_obj_t* parent, const char* text) {
  lv_obj_t* label = make_label(parent, text, &theme().muted14);
  lv_obj_set_style_text_letter_space(label, 2, 0);
  return label;
}

lv_color_t connection_color(bool enabled, bool configured, bool online,
                            bool valid) {
  if (!enabled || !configured) {
    return palette().muted;
  }
  if (online) {
    return palette().green;
  }
  return valid ? palette().amber : palette().red;
}

lv_color_t container_color(const char* state) {
  if (state == nullptr) {
    return palette().muted;
  }
  if (std::strcmp(state, "up") == 0) {
    return palette().green;
  }
  if (std::strcmp(state, "paused") == 0) {
    return palette().amber;
  }
  return palette().red;
}

lv_color_t component_status_color(const char* status) {
  if (status == nullptr) {
    return palette().muted;
  }
  if (std::strcmp(status, "operational") == 0) {
    return palette().green;
  }
  if (std::strcmp(status, "degraded") == 0) {
    return palette().amber;
  }
  if (std::strcmp(status, "outage") == 0 ||
      std::strcmp(status, "partial_outage") == 0) {
    return palette().red;
  }
  return palette().muted;
}

/** The card shows only API and GO, so its headline follows the same pair. */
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

lv_color_t usage_color(uint8_t remaining_pct) {
  const uint8_t remaining = remaining_pct > 100U ? 100U : remaining_pct;
  if (remaining >= 100U) {
    return palette().red;
  }
  if (remaining >= 90U) {
    return palette().orange;
  }
  if (remaining >= 75U) {
    return palette().amber;
  }
  return palette().green;
}

void set_bar_value_if_changed(lv_obj_t* bar, int32_t value) {
  if (bar == nullptr) return;
  if (lv_bar_get_value(bar) != value) {
    lv_bar_set_value(bar, value, LV_ANIM_OFF);
  }
}

void format_ping(const PingInfo& ping, char* out, size_t out_size) {
  if (ping.configured && ping.online) {
    std::snprintf(out, out_size, "%u мс", static_cast<unsigned>(ping.ms));
  } else {
    std::snprintf(out, out_size, "-");
  }
}

void format_speed(uint32_t bytes_per_second, char* out, size_t out_size) {
  if (bytes_per_second >= 1000000U) {
    const uint32_t tenths =
        (bytes_per_second + 50000U) / 100000U;
    std::snprintf(out, out_size, "%u.%u МБ/с",
                  static_cast<unsigned>(tenths / 10U),
                  static_cast<unsigned>(tenths % 10U));
  } else if (bytes_per_second >= 1000U) {
    const uint32_t kbps = (bytes_per_second + 500U) / 1000U;
    std::snprintf(out, out_size, "%u КБ/с", static_cast<unsigned>(kbps));
  } else if (bytes_per_second > 0U) {
    std::snprintf(out, out_size, "%u Б/с",
                  static_cast<unsigned>(bytes_per_second));
  } else {
    std::snprintf(out, out_size, "0 КБ/с");
  }
}

void format_gb(uint64_t bytes, char* out, size_t out_size) {
  if (bytes == 0) {
    std::snprintf(out, out_size, "-");
    return;
  }
  const uint64_t tenths = (bytes + 50000000ULL) / 100000000ULL;
  std::snprintf(out, out_size, "%llu.%llu",
                static_cast<unsigned long long>(tenths / 10ULL),
                static_cast<unsigned long long>(tenths % 10ULL));
}

void format_age(uint32_t age_s, char* out, size_t out_size) {
  if (age_s < 60U) {
    std::snprintf(out, out_size, "только что");
  } else if (age_s < 3600U) {
    std::snprintf(out, out_size, "%u мин назад",
                  static_cast<unsigned>(age_s / 60U));
  } else {
    std::snprintf(out, out_size, "%u ч назад",
                  static_cast<unsigned>(age_s / 3600U));
  }
}

}  // namespace

void dashboard_network_create(DashboardNetwork& d, lv_event_cb_t version_cb,
                              lv_event_cb_t menu_cb) {
  lv_obj_t* scr = lv_obj_create(nullptr);
  lv_obj_remove_style_all(scr);
  lv_obj_add_style(scr, &theme().screen, 0);
  remove_flags(scr, LV_OBJ_FLAG_SCROLLABLE);
  lv_obj_add_flag(scr, LV_OBJ_FLAG_CLICKABLE);
  lv_obj_set_scrollbar_mode(scr, LV_SCROLLBAR_MODE_OFF);
  d.screen = scr;

  status_bar_create(d.status, scr, "⚙", menu_cb, version_cb, true);

  /* ---------------------------------------------------------------- net */
  lv_obj_t* net_card = make_card(scr, kCardX1, kCardY1, kCardW, kCardH);

  lv_obj_t* net_caption = make_caption(net_card, "СЕТЬ");
  lv_obj_set_pos(net_caption, 14, 10);

  d.net_dot = make_dot(net_card, 196, 15, 10, palette().muted);
  d.net_state = make_label(net_card, "Офлайн", &theme().text28);
  lv_obj_set_pos(d.net_state, 14, 30);
  set_long_label(d.net_state, 194, 38, LV_LABEL_LONG_MODE_CLIP);

  lv_obj_t* net_subtitle = make_caption(net_card, "ИНТЕРНЕТ");
  lv_obj_set_pos(net_subtitle, 14, 72);
  lv_obj_set_size(net_subtitle, 194, 17);

  make_divider(net_card, 14, 94, 194);

  const char* const labels[3] = {"GW", "VPS", "DNS"};
  lv_obj_t** values[3] = {&d.net_gw, &d.net_vps, &d.net_dns};
  for (int i = 0; i < 3; ++i) {
    const int32_t y = 104 + i * 28;
    lv_obj_t* caption = make_label(net_card, labels[i], &theme().muted14);
    lv_obj_set_pos(caption, 14, y);
    lv_obj_set_size(caption, 44, 22);
    *values[i] = make_label(net_card, "-", &theme().text18);
    lv_obj_set_pos(*values[i], 64, y);
    set_long_label(*values[i], 144, 24, LV_LABEL_LONG_MODE_CLIP,
                   LV_TEXT_ALIGN_RIGHT);
  }

  /* ------------------------------------------------------------- docker */
  lv_obj_t* docker_card = make_card(scr, kCardX2, kCardY2, kCardW, kCardH);

  lv_obj_t* docker_caption = make_caption(docker_card, "DOCKER");
  lv_obj_set_pos(docker_caption, 14, 10);
  d.docker_dot = make_dot(docker_card, 196, 15, 10, palette().muted);

  for (size_t i = 0; i < kMaxDockerContainers; ++i) {
    const int32_t y = 34 + static_cast<int32_t>(i) * 28;
    DockerRowWidgets& row = d.docker_rows[i];
    row.dot = make_dot(docker_card, 14, y + 5, 8, palette().muted);
    row.name = make_label(docker_card, "-", &theme().text14);
    lv_obj_set_pos(row.name, 28, y);
    set_long_label(row.name, 116, 20, LV_LABEL_LONG_MODE_DOTS);
    row.state = make_label(docker_card, "-", &theme().text14);
    lv_obj_set_pos(row.state, 144, y);
    set_long_label(row.state, 50, 20, LV_LABEL_LONG_MODE_CLIP,
                   LV_TEXT_ALIGN_RIGHT);
  }

  d.docker_resources = make_label(docker_card, "CPU - · RAM -",
                                   &theme().muted14);
  lv_obj_set_pos(d.docker_resources, 14, 178);
  set_long_label(d.docker_resources, 194, 18, LV_LABEL_LONG_MODE_DOTS);

  /* --------------------------------------------------------- transmission */
  lv_obj_t* tx_card = make_card(scr, kCardX1, kCardY2, kCardW, kCardH);

  lv_obj_t* tx_caption = make_caption(tx_card, "TRANSMISSION");
  lv_obj_set_pos(tx_caption, 14, 10);
  d.tx_dot = make_dot(tx_card, 196, 15, 10, palette().muted);

  d.tx_down = make_label(tx_card, "↓ 0 КБ/с", &theme().text16_bold);
  lv_obj_set_pos(d.tx_down, 14, 47);
  set_long_label(d.tx_down, 100, 24, LV_LABEL_LONG_MODE_CLIP);

  d.tx_up = make_label(tx_card, "↑ 0 КБ/с", &theme().muted12);
  lv_obj_set_pos(d.tx_up, 118, 51);
  set_long_label(d.tx_up, 90, 18, LV_LABEL_LONG_MODE_CLIP,
                 LV_TEXT_ALIGN_RIGHT);

  make_divider(tx_card, 14, 86, 194);

  d.tx_active = make_label(tx_card, "Активных - · В очереди -",
                            &theme().muted14);
  lv_obj_set_pos(d.tx_active, 14, 102);
  set_long_label(d.tx_active, 194, 18, LV_LABEL_LONG_MODE_DOTS);

  d.tx_name = make_label(tx_card, "Нет данных", &theme().text14);
  lv_obj_set_pos(d.tx_name, 14, 124);
  set_long_label(d.tx_name, 194, 18, LV_LABEL_LONG_MODE_DOTS);

  d.tx_bar = lv_bar_create(tx_card);
  lv_obj_remove_style_all(d.tx_bar);
  lv_obj_set_pos(d.tx_bar, 14, 146);
  lv_obj_set_size(d.tx_bar, 194, 6);
  lv_obj_set_style_radius(d.tx_bar, LV_RADIUS_CIRCLE, LV_PART_MAIN);
  lv_obj_set_style_bg_color(d.tx_bar, palette().panel_alt, LV_PART_MAIN);
  lv_obj_set_style_bg_opa(d.tx_bar, LV_OPA_COVER, LV_PART_MAIN);
  lv_obj_set_style_radius(d.tx_bar, LV_RADIUS_CIRCLE, LV_PART_INDICATOR);
  lv_obj_set_style_bg_color(d.tx_bar, palette().accent, LV_PART_INDICATOR);
  lv_obj_set_style_bg_opa(d.tx_bar, LV_OPA_COVER, LV_PART_INDICATOR);
  lv_bar_set_range(d.tx_bar, 0, 100);
  lv_bar_set_value(d.tx_bar, 0, LV_ANIM_OFF);

  d.tx_progress = make_label(tx_card, "- · - из - ГБ", &theme().muted14);
  lv_obj_set_pos(d.tx_progress, 14, 160);
  set_long_label(d.tx_progress, 194, 18, LV_LABEL_LONG_MODE_DOTS);

  /* ----------------------------------------------------------- opencode */
  lv_obj_t* opencode_card = make_card(scr, kCardX2, kCardY1, kCardW, kCardH);

  lv_obj_t* opencode_caption = make_caption(opencode_card, "OPENCODE");
  lv_obj_set_pos(opencode_caption, 14, 10);
  d.opencode_dot = make_dot(opencode_card, 196, 15, 10, palette().muted);

  d.opencode_overall = make_label(opencode_card, "Нет данных", &theme().text28);
  lv_obj_set_pos(d.opencode_overall, 14, 30);
  set_long_label(d.opencode_overall, 194, 34, LV_LABEL_LONG_MODE_CLIP);

  static const char* const kNames[kOpenCodeComponentCount] = {"API", "GO"};
  static const int32_t kNameX[kOpenCodeComponentCount] = {14, 112};
  for (size_t i = 0; i < kOpenCodeComponentCount; ++i) {
    const int32_t x = kNameX[i];
    const int32_t y = 70;
    d.opencode_rows[i].dot =
        make_dot(opencode_card, x, y + 5, 8, palette().muted);
    d.opencode_rows[i].name =
        make_label(opencode_card, kNames[i], &theme().text14);
    lv_obj_set_pos(d.opencode_rows[i].name, x + 14, y);
    set_long_label(d.opencode_rows[i].name, 70, 18, LV_LABEL_LONG_MODE_DOTS);
  }

  static const char* const kUsageNames[kOpenCodeUsageMeterCount] = {
      "5h", "W", "M"};
  for (size_t i = 0; i < kOpenCodeUsageMeterCount; ++i) {
    const int32_t y = 98 + static_cast<int32_t>(i) * 28;
    lv_obj_t* caption =
        make_label(opencode_card, kUsageNames[i], &theme().muted12);
    lv_obj_set_pos(caption, 14, y + 1);
    set_long_label(caption, 38, 16, LV_LABEL_LONG_MODE_CLIP);

    lv_obj_t* bar = lv_bar_create(opencode_card);
    lv_obj_remove_style_all(bar);
    lv_obj_set_pos(bar, 56, y + 5);
    lv_obj_set_size(bar, 108, 8);
    lv_obj_set_style_radius(bar, LV_RADIUS_CIRCLE, LV_PART_MAIN);
    lv_obj_set_style_bg_color(bar, palette().panel_alt, LV_PART_MAIN);
    lv_obj_set_style_bg_opa(bar, LV_OPA_COVER, LV_PART_MAIN);
    lv_obj_set_style_radius(bar, LV_RADIUS_CIRCLE, LV_PART_INDICATOR);
    lv_obj_set_style_bg_color(bar, palette().accent, LV_PART_INDICATOR);
    lv_obj_set_style_bg_opa(bar, LV_OPA_COVER, LV_PART_INDICATOR);
    lv_bar_set_range(bar, 0, 100);
    lv_bar_set_value(bar, 0, LV_ANIM_OFF);
    d.opencode_usage[i].bar = bar;

    d.opencode_usage[i].pct =
        make_label(opencode_card, "-", &theme().text14);
    lv_obj_set_pos(d.opencode_usage[i].pct, 168, y);
    set_long_label(d.opencode_usage[i].pct, 40, 18, LV_LABEL_LONG_MODE_CLIP,
                   LV_TEXT_ALIGN_RIGHT);
  }

  d.opencode_updated = make_label(opencode_card, "Обновлено только что",
                                   &theme().muted14);
  lv_obj_set_pos(d.opencode_updated, 14, 184);
  set_long_label(d.opencode_updated, 194, 16, LV_LABEL_LONG_MODE_DOTS);
}

void dashboard_network_update(DashboardNetwork& d, const AppState& state) {
  status_bar_update(d.status, state);
  const Palette& p = palette();
  char buffer[96];

  /* ---------------------------------------------------------------- net */
  const PingInfo& gw = state.pings[kPingGateway];
  const PingInfo& vps = state.pings[kPingVps];
  const PingInfo& dns = state.pings[kPingDns];
  const bool dns_ok = dns.online || !dns.configured;
  const bool online = state.wifi_connected && dns_ok;

  set_label_text(d.net_state, online ? "Онлайн" : "Офлайн");
  set_text_color_if_changed(d.net_state, online ? p.green : p.red);
  set_bg_color_if_changed(d.net_dot, online ? p.green : p.red);

  format_ping(gw, buffer, sizeof(buffer));
  set_label_text(d.net_gw, buffer);

  format_ping(vps, buffer, sizeof(buffer));
  set_label_text(d.net_vps, buffer);

  format_ping(dns, buffer, sizeof(buffer));
  set_label_text(d.net_dns, buffer);

  /* ------------------------------------------------------------- docker */
  const DockerInfo& docker = state.docker;
  lv_color_t docker_color =
      connection_color(docker.enabled, docker.configured, docker.online,
                       docker.valid);
  set_bg_color_if_changed(d.docker_dot, docker_color);

  const bool hide_missing =
      docker.enabled && docker.configured && docker.valid;
  for (size_t i = 0; i < kMaxDockerContainers; ++i) {
    DockerRowWidgets& row = d.docker_rows[i];
    const bool slot = i < docker.count;
    const bool present = slot && docker.containers[i].name[0] != '\0';
    if (present) {
      lv_obj_remove_flag(row.dot, LV_OBJ_FLAG_HIDDEN);
      lv_obj_remove_flag(row.name, LV_OBJ_FLAG_HIDDEN);
      lv_obj_remove_flag(row.state, LV_OBJ_FLAG_HIDDEN);
      set_label_text_safe(row.name, docker.containers[i].name);
      set_label_text_safe(row.state, docker.containers[i].state[0] != '\0'
                                        ? docker.containers[i].state
                                        : "-");
      set_bg_color_if_changed(row.dot,
                              container_color(docker.containers[i].state));
    } else if (slot) {
      // The slot exists even if a too-long name failed to parse; show a dash
      // instead of silently dropping the selected container.
      lv_obj_remove_flag(row.dot, LV_OBJ_FLAG_HIDDEN);
      lv_obj_remove_flag(row.name, LV_OBJ_FLAG_HIDDEN);
      lv_obj_remove_flag(row.state, LV_OBJ_FLAG_HIDDEN);
      set_label_text(row.name, "-");
      set_label_text_safe(row.state, docker.containers[i].state[0] != '\0'
                                        ? docker.containers[i].state
                                        : "-");
      set_bg_color_if_changed(row.dot,
                              container_color(docker.containers[i].state));
    } else if (hide_missing) {
      // A saved filter can show fewer than five rows; do not render dashes.
      lv_obj_add_flag(row.dot, LV_OBJ_FLAG_HIDDEN);
      lv_obj_add_flag(row.name, LV_OBJ_FLAG_HIDDEN);
      lv_obj_add_flag(row.state, LV_OBJ_FLAG_HIDDEN);
    } else {
      lv_obj_remove_flag(row.dot, LV_OBJ_FLAG_HIDDEN);
      lv_obj_remove_flag(row.name, LV_OBJ_FLAG_HIDDEN);
      lv_obj_remove_flag(row.state, LV_OBJ_FLAG_HIDDEN);
      set_label_text(row.name, "-");
      set_label_text(row.state, "-");
      set_bg_color_if_changed(row.dot, p.muted);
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

  /* --------------------------------------------------------- transmission */
  const TransmissionInfo& tx = state.transmission;
  lv_color_t tx_color =
      connection_color(tx.enabled, tx.configured, tx.online, tx.valid);
  set_bg_color_if_changed(d.tx_dot, tx_color);

  if (tx.valid) {
    format_speed(tx.down_bps, buffer, sizeof(buffer));
    char down[128];
    std::snprintf(down, sizeof(down), "↓ %s", buffer);
    set_label_text(d.tx_down, down);

    format_speed(tx.up_bps, buffer, sizeof(buffer));
    char up[128];
    std::snprintf(up, sizeof(up), "↑ %s", buffer);
    set_label_text(d.tx_up, up);

    std::snprintf(buffer, sizeof(buffer), "Активных %u · В очереди %u",
                  static_cast<unsigned>(tx.active),
                  static_cast<unsigned>(tx.queued));
    set_label_text(d.tx_active, buffer);

    if (tx.torrent_valid) {
      set_label_text_safe(d.tx_name,
                          tx.torrent_name[0] != '\0' ? tx.torrent_name : "-");
    } else {
      set_label_text(d.tx_name, "Нет активных");
    }

    const uint8_t progress =
        tx.progress_pct > 100 ? 100 : tx.progress_pct;
    lv_bar_set_value(d.tx_bar, progress, LV_ANIM_OFF);

    if (tx.total_bytes > 0) {
      char downloaded[24];
      char total[24];
      format_gb(tx.downloaded_bytes, downloaded, sizeof(downloaded));
      format_gb(tx.total_bytes, total, sizeof(total));
      std::snprintf(buffer, sizeof(buffer), "%u%% · %s из %s ГБ",
                    static_cast<unsigned>(progress), downloaded, total);
    } else {
      std::snprintf(buffer, sizeof(buffer), "%u%% · - из - ГБ",
                    static_cast<unsigned>(progress));
    }
    set_label_text(d.tx_progress, buffer);
  } else {
    set_label_text(d.tx_down, "↓ -");
    set_label_text(d.tx_up, "↑ -");
    set_label_text(d.tx_active, "Активных - · В очереди -");
    set_label_text_safe(d.tx_name,
                        tx.status[0] != '\0' ? tx.status : "Нет данных");
    lv_bar_set_value(d.tx_bar, 0, LV_ANIM_OFF);
    set_label_text(d.tx_progress, "- · - из - ГБ");
  }

  /* ----------------------------------------------------------- opencode */
  const OpenCodeInfo& opencode = state.opencode;
  const bool opencode_valid = opencode.valid;
  const char* opencode_status =
      opencode_valid ? visible_overall_status(opencode) : "unknown";
  lv_color_t opencode_color =
      connection_color(opencode.enabled, opencode.configured, opencode.online,
                       opencode.valid);
  if (opencode_valid) {
    if (!opencode.online || opencode.stale) {
      opencode_color = p.amber;
    } else {
      opencode_color = component_status_color(opencode_status);
    }
  }
  set_bg_color_if_changed(d.opencode_dot, opencode_color);

  const char* overall_text = "Нет данных";
  if (opencode_valid) {
    if (opencode.stale) {
      overall_text = "Устарело";
    } else if (std::strcmp(opencode_status, "operational") == 0) {
      overall_text = "Работает";
    } else if (std::strcmp(opencode_status, "degraded") == 0) {
      overall_text = "Сбои";
    } else if (std::strcmp(opencode_status, "outage") == 0 ||
               std::strcmp(opencode_status, "partial_outage") == 0) {
      overall_text = "Сбой";
    } else if (std::strcmp(opencode_status, "unknown") == 0) {
      overall_text = "Неизвестно";
    }
  }
  set_label_text(d.opencode_overall, overall_text);
  set_text_color_if_changed(d.opencode_overall, opencode_color);

  for (size_t i = 0; i < kOpenCodeComponentCount; ++i) {
    const char* status = opencode_valid ? opencode.components[i] : "unknown";
    set_bg_color_if_changed(d.opencode_rows[i].dot,
                            component_status_color(status));
  }

  for (size_t i = 0; i < kOpenCodeUsageMeterCount; ++i) {
    auto& row = d.opencode_usage[i];
    const OpenCodeUsageMeter& meter = opencode.usage[i];
    const bool show = opencode_valid && meter.valid;
    const uint8_t remaining = show ? meter.remaining_pct : 0;
    const uint8_t used = show ? opencode_used_percent(remaining) : 0;
    const lv_color_t color = show ? usage_color(remaining) : p.muted;
    set_bar_value_if_changed(row.bar, used);
    set_bg_color_if_changed(row.bar, p.panel_alt, LV_PART_MAIN);
    set_bg_color_if_changed(row.bar, color, LV_PART_INDICATOR);
    if (show) {
      std::snprintf(buffer, sizeof(buffer), "%u%%",
                    static_cast<unsigned>(used));
      set_label_text(row.pct, buffer);
      set_text_color_if_changed(row.pct, color);
    } else {
      set_label_text(row.pct, "-");
      set_text_color_if_changed(row.pct, p.muted);
    }
  }

  if (opencode_valid && opencode.updated_uptime_s != 0) {
    char age[32] = {};
    const uint32_t seconds =
        state.uptime_s >= opencode.updated_uptime_s
            ? state.uptime_s - opencode.updated_uptime_s
            : 0;
    format_age(seconds, age, sizeof(age));
    std::snprintf(buffer, sizeof(buffer), "Обновлено %s", age);
  } else if (opencode_valid) {
    std::snprintf(buffer, sizeof(buffer), "Обновлено только что");
  } else {
    std::snprintf(buffer, sizeof(buffer), "%s",
                  opencode.status[0] != '\0' ? opencode.status : "Нет данных");
  }
  set_label_text(d.opencode_updated, buffer);
}

}  // namespace ui
}  // namespace tablo
