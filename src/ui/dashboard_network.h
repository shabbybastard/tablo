#pragma once

#include <cstdint>

#include <lvgl.h>

#include "core/app_state.h"
#include "status_bar.h"

namespace tablo {
namespace ui {

struct DockerRowWidgets {
  lv_obj_t* dot = nullptr;
  lv_obj_t* name = nullptr;
  lv_obj_t* state = nullptr;
};

struct DashboardNetwork {
  lv_obj_t* screen = nullptr;
  StatusBar status;

  lv_obj_t* net_dot = nullptr;
  lv_obj_t* net_state = nullptr;
  lv_obj_t* net_gw = nullptr;
  lv_obj_t* net_vps = nullptr;
  lv_obj_t* net_dns = nullptr;

  lv_obj_t* docker_dot = nullptr;
  DockerRowWidgets docker_rows[kMaxDockerContainers];
  lv_obj_t* docker_resources = nullptr;

  lv_obj_t* tx_dot = nullptr;
  lv_obj_t* tx_down = nullptr;
  lv_obj_t* tx_up = nullptr;
  lv_obj_t* tx_active = nullptr;
  lv_obj_t* tx_name = nullptr;
  lv_obj_t* tx_bar = nullptr;
  lv_obj_t* tx_progress = nullptr;

  lv_obj_t* opencode_dot = nullptr;
  lv_obj_t* opencode_overall = nullptr;
  lv_obj_t* opencode_updated = nullptr;
  struct OpenCodeRow {
    lv_obj_t* dot = nullptr;
    lv_obj_t* name = nullptr;
  };
  OpenCodeRow opencode_rows[kOpenCodeComponentCount];
  struct OpenCodeUsageRow {
    lv_obj_t* bar = nullptr;
    lv_obj_t* pct = nullptr;
  };
  OpenCodeUsageRow opencode_usage[kOpenCodeUsageMeterCount];
};

void dashboard_network_create(DashboardNetwork& dash, lv_event_cb_t version_cb,
                              lv_event_cb_t menu_cb);
void dashboard_network_update(DashboardNetwork& dash, const AppState& state);

}  // namespace ui
}  // namespace tablo
