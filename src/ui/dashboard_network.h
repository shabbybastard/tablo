#pragma once

#include <cstdint>

#include <lvgl.h>

#include "core/app_state.h"
#include "dashboard.h"
#include "status_bar.h"

namespace tablo {
namespace ui {

struct DockerRowWidgets {
  lv_obj_t* dot = nullptr;
  lv_obj_t* name = nullptr;
  lv_obj_t* state_pill = nullptr;
  lv_obj_t* state = nullptr;
};

/** Placement of the service cards inside a home screen. */
struct NetworkLayout {
  CardRect net{};
  CardRect docker{};
  CardRect tx{};
  CardRect opencode{};
};

struct DashboardNetwork {
  lv_obj_t* screen = nullptr;
  StatusBar status;

  bool full_width = true;
  bool has_net = false;
  bool has_docker = false;
  bool has_tx = false;
  bool has_opencode = false;

  lv_obj_t* net_dot = nullptr;
  lv_obj_t* net_state = nullptr;
  lv_obj_t* net_gw = nullptr;
  lv_obj_t* net_vps = nullptr;
  lv_obj_t* net_dns = nullptr;

  lv_obj_t* docker_dot = nullptr;
  lv_obj_t* docker_state = nullptr;
  DockerRowWidgets docker_rows[kMaxDockerContainers];
  lv_obj_t* docker_resources = nullptr;

  lv_obj_t* tx_dot = nullptr;
  lv_obj_t* tx_state = nullptr;
  lv_obj_t* tx_hero_right = nullptr;
  lv_obj_t* tx_down = nullptr;
  lv_obj_t* tx_down_unit = nullptr;
  lv_obj_t* tx_up = nullptr;
  lv_obj_t* tx_up_value = nullptr;
  lv_obj_t* tx_up_unit = nullptr;
  lv_obj_t* tx_active = nullptr;
  lv_obj_t* tx_name = nullptr;
  lv_obj_t* tx_bar = nullptr;
  lv_obj_t* tx_progress = nullptr;

  lv_obj_t* opencode_dot = nullptr;
  lv_obj_t* opencode_peak = nullptr;
  lv_obj_t* opencode_peak_label = nullptr;
  lv_obj_t* opencode_overall = nullptr;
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

void dashboard_network_create(DashboardNetwork& dash,
                              const NetworkLayout& layout,
                              lv_event_cb_t version_cb, lv_event_cb_t menu_cb);
void dashboard_network_update(DashboardNetwork& dash, const AppState& state);

}  // namespace ui
}  // namespace tablo
