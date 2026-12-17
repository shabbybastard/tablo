#pragma once

#include <cstdint>

#include <lvgl.h>

#include "core/app_state.h"

namespace tablo {
namespace ui {

/** One selectable row of the Wi-Fi scan list. */
struct WifiNetworkRow {
  lv_obj_t* row = nullptr;
  lv_obj_t* dot = nullptr;
  lv_obj_t* ssid = nullptr;
  lv_obj_t* rssi = nullptr;
  lv_obj_t* lock = nullptr;
};

struct WifiScreen {
  lv_obj_t* screen = nullptr;

  lv_obj_t* current_dot = nullptr;
  lv_obj_t* current_state = nullptr;
  lv_obj_t* current_label = nullptr;

  lv_obj_t* list = nullptr;
  WifiNetworkRow rows[kMaxWifiScan];
  lv_obj_t* status_label = nullptr;
  lv_obj_t* connect_button = nullptr;

  uint32_t last_generation = 0;
  uint8_t last_count = 0;
  uint16_t selected_index = 0;
  char last_connected_ssid[33] = "";
  void* password_modal = nullptr;
};

void wifi_create(WifiScreen& wifi, lv_event_cb_t version_cb,
                 lv_event_cb_t menu_cb);
void wifi_update(WifiScreen& wifi, const AppState& state);
/** Ask the net worker for a fresh scan and show progress in the UI. */
void wifi_refresh(WifiScreen& wifi);
void wifi_hide_password(WifiScreen& wifi);

}  // namespace ui
}  // namespace tablo
