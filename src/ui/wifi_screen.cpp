#include "wifi_screen.h"

#include <cstdio>
#include <cstring>

#include "core/platform.h"
#include "core/state_store.h"
#include "status_bar.h"
#include "theme.h"
#include "ui_theme.h"
#include "widgets.h"

namespace tablo {
namespace ui {
namespace {
constexpr int32_t kRssiWidth = 38;
constexpr int32_t kSignalWidth = 92;

/* -------------------------------------------------------- password modal */

struct PasswordModal {
  WifiScreen* screen = nullptr;
  lv_obj_t* overlay = nullptr;
  lv_obj_t* textarea = nullptr;
  char ssid[33] = "";
};

void close_password(PasswordModal* modal) {
  if (modal == nullptr) return;
  if (modal->screen != nullptr) modal->screen->password_modal = nullptr;
  if (modal->overlay != nullptr) lv_obj_delete(modal->overlay);
  delete modal;
}

void password_cancel_cb(lv_event_t* event) {
  close_password(static_cast<PasswordModal*>(lv_event_get_user_data(event)));
}

void password_connect_cb(lv_event_t* event) {
  auto* modal = static_cast<PasswordModal*>(lv_event_get_user_data(event));
  if (modal == nullptr || modal->textarea == nullptr) return;
  char ssid[sizeof(modal->ssid)] = {};
  char password[65] = {};
  std::snprintf(ssid, sizeof(ssid), "%s", modal->ssid);
  std::snprintf(password, sizeof(password), "%s",
                lv_textarea_get_text(modal->textarea));
  close_password(modal);
  platform().connectWifi(ssid, password);
}

void open_password(WifiScreen& screen, const char* ssid) {
  if (screen.password_modal != nullptr || ssid == nullptr) return;
  auto* modal = new PasswordModal();
  modal->screen = &screen;
  std::snprintf(modal->ssid, sizeof(modal->ssid), "%s", ssid);
  screen.password_modal = modal;

  char subtitle[64] = {};
  std::snprintf(subtitle, sizeof(subtitle), "%s", modal->ssid);
  UiTextModalOptions options;
  options.title = "Пароль Wi-Fi";
  options.subtitle = subtitle;
  options.placeholder = "Пароль";
  options.max_length = 64;
  options.password = true;
  UiTextModalWidgets widgets = ui_text_modal(options);
  modal->overlay = widgets.overlay;
  modal->textarea = widgets.textarea;

  ui_button(widgets.actions, "Отмена", false, password_cancel_cb, modal);
  ui_button(widgets.actions, "Подключить", true, password_connect_cb, modal);
}

/* ------------------------------------------------------------- network list */

void apply_row_selection(WifiScreen& wifi) {
  for (size_t i = 0; i < kMaxWifiScan; ++i) {
    WifiNetworkRow& item = wifi.rows[i];
    if (item.row == nullptr) continue;
    const bool selected = static_cast<uint16_t>(i) == wifi.selected_index;
    lv_obj_set_style_bg_opa(item.row, selected ? LV_OPA_COVER : LV_OPA_TRANSP,
                            0);
    lv_obj_set_style_border_opa(
        item.row, selected ? LV_OPA_COVER : LV_OPA_TRANSP, 0);
  }
}

void network_row_cb(lv_event_t* event) {
  auto* wifi = static_cast<WifiScreen*>(lv_event_get_user_data(event));
  lv_obj_t* row = static_cast<lv_obj_t*>(lv_event_get_current_target(event));
  if (wifi == nullptr || row == nullptr) return;
  const int index = static_cast<int>(
      reinterpret_cast<intptr_t>(lv_obj_get_user_data(row)));
  if (index < 0 || index >= static_cast<int>(kMaxWifiScan)) return;
  wifi->selected_index = static_cast<uint16_t>(index);
  apply_row_selection(*wifi);
}

void create_network_row(WifiScreen& wifi, lv_obj_t* list, uint16_t index) {
  WifiNetworkRow& item = wifi.rows[index];
  lv_obj_t* row = lv_obj_create(list);
  lv_obj_remove_style_all(row);
  lv_obj_add_flag(row, LV_OBJ_FLAG_EVENT_BUBBLE);
  lv_obj_add_flag(row, LV_OBJ_FLAG_CLICKABLE);
  lv_obj_set_size(row, LV_PCT(100), UI_SELECT_ROW_H);
  lv_obj_set_layout(row, LV_LAYOUT_FLEX);
  lv_obj_set_flex_flow(row, LV_FLEX_FLOW_ROW);
  lv_obj_set_flex_align(row, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER,
                        LV_FLEX_ALIGN_START);
  lv_obj_set_style_pad_hor(row, UI_GAP, 0);
  lv_obj_set_style_pad_ver(row, 0, 0);
  lv_obj_set_style_pad_column(row, UI_GAP_INLINE, 0);
  lv_obj_set_style_radius(row, UI_RADIUS_INNER, 0);
  set_bg_role(row, UiColorRole::PanelAlt);
  lv_obj_set_style_bg_opa(row, LV_OPA_TRANSP, 0);
  lv_obj_set_style_border_width(row, UI_BORDER_W, 0);
  set_border_role(row, UiColorRole::Accent);
  lv_obj_set_style_border_opa(row, LV_OPA_TRANSP, 0);
  lv_obj_set_style_bg_opa(row, LV_OPA_COVER, LV_STATE_PRESSED);
  remove_flags(row, LV_OBJ_FLAG_SCROLLABLE);
  lv_obj_set_scrollbar_mode(row, LV_SCROLLBAR_MODE_OFF);
  lv_obj_set_user_data(row, reinterpret_cast<void*>(
                                static_cast<intptr_t>(index)));
  lv_obj_add_event_cb(row, network_row_cb, LV_EVENT_CLICKED, &wifi);
  lv_obj_add_flag(row, LV_OBJ_FLAG_HIDDEN);
  item.row = row;

  item.dot = make_status_dot(row, UiColorRole::Green);
  lv_obj_set_style_bg_opa(item.dot, LV_OPA_TRANSP, 0);

  item.ssid = make_label(row, "-", nullptr);
  lv_obj_set_style_text_font(item.ssid, UI_FONT_BODY, 0);
  set_text_role(item.ssid, UiColorRole::Text);
  lv_obj_set_width(item.ssid, 0);
  lv_obj_set_flex_grow(item.ssid, 1);
  lv_label_set_long_mode(item.ssid, LV_LABEL_LONG_MODE_DOTS);

  lv_obj_t* status = make_flex_row(row, UI_GAP_INLINE);
  /* Fixed cluster width: a content-sized flex row is not re-measured when the
   * RSSI text changes, which used to clip "-63 дБм" down to "м *". */
  lv_obj_set_width(status, kSignalWidth);
  lv_obj_set_flex_align(status, LV_FLEX_ALIGN_END, LV_FLEX_ALIGN_END,
                        LV_FLEX_ALIGN_START);

  item.rssi = make_label(status, "-", nullptr);
  lv_obj_set_style_text_font(item.rssi, UI_FONT_BODY, 0);
  set_text_role(item.rssi, UiColorRole::Muted);
  lv_obj_set_style_text_align(item.rssi, LV_TEXT_ALIGN_RIGHT, 0);
  lv_obj_set_size(item.rssi, kRssiWidth, LV_SIZE_CONTENT);

  lv_obj_t* unit = make_label(status, "дБм", nullptr);
  lv_obj_set_style_text_font(unit, UI_FONT_CAPTION, 0);
  set_text_role(unit, UiColorRole::MutedDim);
  lv_obj_set_style_pad_bottom(unit, UI_UNIT_BASELINE_BODY, 0);
  lv_obj_set_size(unit, LV_SIZE_CONTENT, LV_SIZE_CONTENT);

  item.lock = make_label(status, "*", nullptr);
  lv_obj_set_style_text_font(item.lock, UI_FONT_CAPTION_BOLD, 0);
  set_text_role(item.lock, UiColorRole::Muted);
  lv_obj_set_style_pad_bottom(item.lock, UI_UNIT_BASELINE_BODY, 0);
  lv_obj_set_size(item.lock, LV_SIZE_CONTENT, LV_SIZE_CONTENT);
}

void update_connection_dots(WifiScreen& wifi, const AppState& state) {
  const size_t count = state.wifi_scan.count;
  for (size_t i = 0; i < kMaxWifiScan; ++i) {
    WifiNetworkRow& item = wifi.rows[i];
    if (item.row == nullptr) continue;
    const bool connected =
        i < count && state.wifi_connected && state.wifi_ssid[0] != '\0' &&
        std::strcmp(state.wifi_ssid, state.wifi_scan.entries[i].ssid) == 0;
    lv_obj_set_style_bg_opa(item.dot, connected ? LV_OPA_COVER : LV_OPA_TRANSP,
                            0);
    if (connected) set_bg_role_if_changed(item.dot, UiColorRole::Green);
  }
}

void rebuild_networks(WifiScreen& wifi, const AppState& state) {
  const size_t count = state.wifi_scan.count;
  char ssid[64] = {};
  char buffer[16] = {};
  for (size_t i = 0; i < kMaxWifiScan; ++i) {
    WifiNetworkRow& item = wifi.rows[i];
    if (item.row == nullptr) continue;
    if (i >= count) {
      lv_obj_add_flag(item.row, LV_OBJ_FLAG_HIDDEN);
      continue;
    }
    lv_obj_remove_flag(item.row, LV_OBJ_FLAG_HIDDEN);
    sanitize_text(state.wifi_scan.entries[i].ssid, ssid, sizeof(ssid));
    if (ssid[0] == '\0') {
      std::snprintf(ssid, sizeof(ssid), "Без имени");
    }
    set_label_text(item.ssid, ssid);
    std::snprintf(buffer, sizeof(buffer), "%d",
                  static_cast<int>(state.wifi_scan.entries[i].rssi));
    set_label_text(item.rssi, buffer);
    if (state.wifi_scan.entries[i].secure) {
      lv_obj_remove_flag(item.lock, LV_OBJ_FLAG_HIDDEN);
    } else {
      lv_obj_add_flag(item.lock, LV_OBJ_FLAG_HIDDEN);
    }
  }

  if (static_cast<size_t>(wifi.selected_index) >= count) {
    wifi.selected_index = 0;
  }
  apply_row_selection(wifi);
  update_connection_dots(wifi, state);

  if (count == 0) {
    lv_obj_add_state(wifi.connect_button, LV_STATE_DISABLED);
  } else {
    lv_obj_remove_state(wifi.connect_button, LV_STATE_DISABLED);
  }

  wifi.last_generation = state.wifi_scan.generation;
  wifi.last_count = static_cast<uint8_t>(count);
  const char* connected = state.wifi_connected ? state.wifi_ssid : "";
  std::snprintf(wifi.last_connected_ssid, sizeof(wifi.last_connected_ssid),
                "%s", connected);
}

/* ---------------------------------------------------------------- callbacks */

void connect_cb(lv_event_t* event) {
  auto* screen = static_cast<WifiScreen*>(lv_event_get_user_data(event));
  if (screen == nullptr) return;
  const AppState state = g_state.snapshot();
  const uint16_t index = screen->selected_index;
  if (index >= state.wifi_scan.count) return;
  const WifiScanEntry& entry = state.wifi_scan.entries[index];
  if (entry.secure) {
    open_password(*screen, entry.ssid);
  } else {
    platform().connectWifi(entry.ssid, "");
  }
}

void refresh_cb(lv_event_t* event) {
  auto* screen = static_cast<WifiScreen*>(lv_event_get_user_data(event));
  if (screen != nullptr) wifi_refresh(*screen);
}

}  // namespace

void wifi_refresh(WifiScreen& wifi) {
  set_label_text(wifi.status_label, "Сканирование...");
  lv_obj_add_state(wifi.connect_button, LV_STATE_DISABLED);
  platform().requestWifiScan();
}

void wifi_create(WifiScreen& wifi, lv_event_cb_t version_cb,
                 lv_event_cb_t menu_cb) {
  (void)version_cb;
  lv_obj_t* scr = ui_screen();
  wifi.screen = scr;

  ui_header_sub(scr, "Wi-Fi", menu_cb);

  lv_obj_t* content = make_flex_column(scr, UI_GAP);
  lv_obj_set_width(content, LV_PCT(100));
  lv_obj_set_flex_grow(content, 1);

  /* Current network. */
  lv_obj_t* current_card = ui_card(content);
  lv_obj_set_width(current_card, LV_PCT(100));
  lv_obj_set_height(current_card, LV_SIZE_CONTENT);

  ui_card_header(current_card, "ТЕКУЩАЯ СЕТЬ", "ОФЛАЙН", &wifi.current_dot,
                 &wifi.current_state);
  set_text_role(wifi.current_state, UiColorRole::Red);

  wifi.current_label = make_label(current_card, "Сейчас: не задана", nullptr);
  lv_obj_set_style_text_font(wifi.current_label, UI_FONT_BODY, 0);
  set_text_role(wifi.current_label, UiColorRole::Text);
  lv_obj_set_width(wifi.current_label, LV_PCT(100));
  lv_label_set_long_mode(wifi.current_label, LV_LABEL_LONG_MODE_DOTS);

  /* Available networks. */
  lv_obj_t* card = ui_card(content);
  lv_obj_set_width(card, LV_PCT(100));
  lv_obj_set_flex_grow(card, 1);
  lv_obj_set_style_pad_row(card, UI_INNER_PAD, 0);

  lv_obj_t* header = ui_card_header_row(card);
  make_caption(header, "ДОСТУПНЫЕ СЕТИ");
  wifi.status_label = make_label(header, "", nullptr);
  lv_obj_set_style_text_font(wifi.status_label, UI_FONT_CAPTION, 0);
  set_text_role(wifi.status_label, UiColorRole::Muted);
  lv_obj_set_style_text_align(wifi.status_label, LV_TEXT_ALIGN_RIGHT, 0);
  lv_obj_set_width(wifi.status_label, 0);
  lv_obj_set_flex_grow(wifi.status_label, 1);
  lv_label_set_long_mode(wifi.status_label, LV_LABEL_LONG_MODE_DOTS);

  wifi.list = lv_obj_create(card);
  lv_obj_remove_style_all(wifi.list);
  lv_obj_add_flag(wifi.list, LV_OBJ_FLAG_EVENT_BUBBLE);
  lv_obj_set_layout(wifi.list, LV_LAYOUT_FLEX);
  lv_obj_set_flex_flow(wifi.list, LV_FLEX_FLOW_COLUMN);
  lv_obj_set_flex_align(wifi.list, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_START,
                        LV_FLEX_ALIGN_START);
  lv_obj_set_style_pad_all(wifi.list, 0, 0);
  lv_obj_set_style_pad_row(wifi.list, UI_GAP_INLINE, 0);
  lv_obj_set_style_pad_right(wifi.list, UI_GAP_INLINE, 0);
  lv_obj_set_width(wifi.list, LV_PCT(100));
  lv_obj_set_height(wifi.list, 0);
  lv_obj_set_flex_grow(wifi.list, 1);
  lv_obj_set_scroll_dir(wifi.list, LV_DIR_VER);
  lv_obj_set_scrollbar_mode(wifi.list, LV_SCROLLBAR_MODE_AUTO);
  lv_obj_set_style_width(wifi.list, UI_GAP_INLINE, LV_PART_SCROLLBAR);
  lv_obj_set_style_radius(wifi.list, UI_RADIUS_FULL, LV_PART_SCROLLBAR);
  set_bg_role(wifi.list, UiColorRole::MutedDim, LV_PART_SCROLLBAR);
  lv_obj_set_style_bg_opa(wifi.list, LV_OPA_COVER, LV_PART_SCROLLBAR);

  for (size_t i = 0; i < kMaxWifiScan; ++i) {
    create_network_row(wifi, wifi.list, static_cast<uint16_t>(i));
  }

  lv_obj_t* actions = ui_btn_row(card);
  ui_button(actions, "Обновить", false, refresh_cb, &wifi);
  wifi.connect_button =
      ui_button(actions, "Подключиться", true, connect_cb, &wifi);

}

void wifi_hide_password(WifiScreen& wifi) {
  close_password(static_cast<PasswordModal*>(wifi.password_modal));
}

void wifi_update(WifiScreen& wifi, const AppState& state) {
  const bool online = state.wifi_connected;
  set_label_text(wifi.current_state, online ? "ОНЛАЙН" : "ОФЛАЙН");
  const UiColorRole state_role = online ? UiColorRole::Green : UiColorRole::Red;
  set_text_role_if_changed(wifi.current_state, state_role);
  set_bg_role_if_changed(wifi.current_dot, state_role);

  char current[64] = {};
  if (state.wifi_ssid[0] != '\0') {
    std::snprintf(current, sizeof(current), "Сейчас: %s", state.wifi_ssid);
  } else {
    std::snprintf(current, sizeof(current), "Сейчас: не задана");
  }
  set_label_text_safe(wifi.current_label, current);

  if (state.wifi_status[0] != '\0') {
    set_label_text_safe(wifi.status_label, state.wifi_status);
  }
  if (state.wifi_scan.scanning) {
    set_label_text(wifi.status_label, "Сканирование...");
    lv_obj_add_state(wifi.connect_button, LV_STATE_DISABLED);
    return;
  }
  if (state.wifi_scan.generation != wifi.last_generation ||
      state.wifi_scan.count != wifi.last_count) {
    rebuild_networks(wifi, state);
    if (state.wifi_scan.count == 0) {
      set_label_text(wifi.status_label, "Сети не найдены");
    } else {
      char status[48] = {};
      std::snprintf(status, sizeof(status), "Найдено: %u",
                    static_cast<unsigned>(state.wifi_scan.count));
      set_label_text(wifi.status_label, status);
    }
    return;
  }

  /* The connected network can change without a new scan. */
  const char* connected = online ? state.wifi_ssid : "";
  if (std::strcmp(wifi.last_connected_ssid, connected) != 0) {
    std::snprintf(wifi.last_connected_ssid, sizeof(wifi.last_connected_ssid),
                  "%s", connected);
    update_connection_dots(wifi, state);
  }
}

}  // namespace ui
}  // namespace tablo
