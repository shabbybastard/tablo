#include "update_modal.h"

#include <cstdio>

#include "core/platform.h"
#include "theme.h"
#include "ui_theme.h"
#include "widgets.h"

namespace tablo {
namespace ui {
namespace {
constexpr int32_t kPercentWidth = 72;

/** OTA progress line: bar on the left, METRIC number and "%" on the right. */
void set_progress_visible(UpdateModal& m, bool visible) {
  if (m.progress_row == nullptr) {
    return;
  }
  if (visible) {
    remove_flags(m.progress_row, LV_OBJ_FLAG_HIDDEN);
  } else {
    lv_obj_add_flag(m.progress_row, LV_OBJ_FLAG_HIDDEN);
  }
}

void set_progress_value(UpdateModal& m, int percent) {
  if (percent < 0) {
    percent = 0;
  } else if (percent > 100) {
    percent = 100;
  }
  if (m.progress != nullptr) {
    lv_bar_set_value(m.progress, percent, LV_ANIM_OFF);
  }
  if (m.progress_value != nullptr) {
    char buffer[8];
    std::snprintf(buffer, sizeof(buffer), "%d", percent);
    set_label_text(m.progress_value, buffer);
  }
}

void later_cb(lv_event_t* event) {
  auto* modal = static_cast<UpdateModal*>(lv_event_get_user_data(event));
  if (modal != nullptr) {
    update_modal_hide(*modal);
  }
}

void install_cb(lv_event_t* event) {
  auto* modal = static_cast<UpdateModal*>(lv_event_get_user_data(event));
  if (modal == nullptr || modal->installing) {
    return;
  }
  modal->installing = true;
  platform().installUpdate();
  // The render task is paused while the image is downloaded and written, so
  // a live progress indicator cannot be shown; keep the row hidden and use
  // the status text instead.
  set_progress_visible(*modal, false);
  set_label_text(modal->status, "Установка…");
  set_text_role_if_changed(modal->status, UiColorRole::Muted);
  lv_obj_add_state(modal->update_button, LV_STATE_DISABLED);
}

}  // namespace

void update_modal_create(UpdateModal& m) {
  UiModal base = ui_modal_open(true, false);
  m.overlay = base.overlay;
  m.panel = base.panel;
  lv_obj_t* icon_row = make_flex_row(m.panel, UI_GAP_INLINE);
  lv_obj_set_width(icon_row, LV_PCT(100));
  lv_obj_set_flex_align(icon_row, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER,
                        LV_FLEX_ALIGN_START);
  m.icon = lv_obj_create(icon_row);
  lv_obj_remove_style_all(m.icon);
  lv_obj_set_size(m.icon, UI_ICON_SIZE, UI_ICON_SIZE);
  lv_obj_set_style_radius(m.icon, UI_RADIUS_FULL, 0);
  lv_obj_set_style_bg_opa(m.icon, LV_OPA_COVER, 0);
  set_bg_role(m.icon, UiColorRole::Accent);
  remove_flags(m.icon, LV_OBJ_FLAG_CLICKABLE | LV_OBJ_FLAG_SCROLLABLE);
  m.icon_label = make_label(m.icon, "\xE2\x86\x93", nullptr);
  lv_obj_set_style_text_font(m.icon_label, UI_FONT_METRIC, 0);
  set_text_role(m.icon_label, UiColorRole::DarkText);
  lv_obj_center(m.icon_label);
  m.title = make_label(m.panel, "Доступно обновление", nullptr);
  lv_obj_set_style_text_font(m.title, UI_FONT_METRIC, 0);
  set_text_role(m.title, UiColorRole::Text);
  lv_obj_set_style_text_align(m.title, LV_TEXT_ALIGN_CENTER, 0);
  lv_obj_set_size(m.title, LV_PCT(100), UI_METRIC_LINE_H);
  lv_label_set_long_mode(m.title, LV_LABEL_LONG_MODE_DOTS);
  m.version = make_label(m.panel, "Версия -", nullptr);
  lv_obj_set_style_text_font(m.version, UI_FONT_BODY, 0);
  set_text_role(m.version, UiColorRole::Accent);
  lv_obj_set_style_text_align(m.version, LV_TEXT_ALIGN_CENTER, 0);
  lv_obj_set_width(m.version, LV_PCT(100));
  lv_label_set_long_mode(m.version, LV_LABEL_LONG_MODE_DOTS);
  m.status = make_label(m.panel, "Доступна новая прошивка", nullptr);
  lv_obj_set_style_text_font(m.status, UI_FONT_CAPTION, 0);
  set_text_role(m.status, UiColorRole::Muted);
  lv_obj_set_style_text_align(m.status, LV_TEXT_ALIGN_CENTER, 0);
  lv_obj_set_size(m.status, LV_PCT(100), UI_CAPTION_LINE_H);
  lv_label_set_long_mode(m.status, LV_LABEL_LONG_MODE_DOTS);
  m.progress_row = make_flex_row(m.panel, UI_GAP_BAR);
  lv_obj_set_width(m.progress_row, LV_PCT(100));
  lv_obj_set_flex_align(m.progress_row, LV_FLEX_ALIGN_START,
                        LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_START);
  m.progress = make_progress_bar(m.progress_row, UiColorRole::Accent);
  lv_obj_set_width(m.progress, 0);
  lv_obj_set_flex_grow(m.progress, 1);
  lv_obj_t* value_row = make_flex_row(m.progress_row, UI_GAP_INLINE);
  lv_obj_set_size(value_row, kPercentWidth, LV_SIZE_CONTENT);
  lv_obj_set_flex_align(value_row, LV_FLEX_ALIGN_END, LV_FLEX_ALIGN_END,
                        LV_FLEX_ALIGN_START);
  make_value_unit(value_row, &m.progress_value, nullptr, "0", "%",
                  UiValueScale::Metric);

  set_progress_visible(m, false);
  lv_obj_t* buttons = ui_btn_row(m.panel);
  m.later_button = ui_button(buttons, "Позже", false, later_cb, &m);
  m.update_button = ui_button(buttons, "Обновить", true, install_cb, &m);
}

void update_modal_show(UpdateModal& m, const char* version,
                       const char* status) {
  if (m.overlay == nullptr) {
    return;
  }
  m.installing = false;
  lv_obj_remove_state(m.update_button, LV_STATE_DISABLED);
  set_progress_visible(m, false);
  set_progress_value(m, 0);

  char buffer[96];
  if (version != nullptr && version[0] != '\0') {
    std::snprintf(buffer, sizeof(buffer), "Версия %s", version);
  } else {
    std::snprintf(buffer, sizeof(buffer), "Версия -");
  }
  set_label_text(m.version, buffer);
  set_label_text_safe(m.status,
                      status != nullptr && status[0] != '\0'
                          ? status
                          : "Доступна новая прошивка");
  set_text_role_if_changed(m.status, UiColorRole::Muted);

  remove_flags(m.overlay, LV_OBJ_FLAG_HIDDEN);
  lv_obj_move_to_index(m.overlay, -1);
  m.visible = true;
}

void update_modal_hide(UpdateModal& m) {
  if (m.overlay == nullptr) {
    return;
  }
  lv_obj_add_flag(m.overlay, LV_OBJ_FLAG_HIDDEN);
  m.visible = false;
}

void update_modal_update(UpdateModal& m, const AppState& state) {
  if (!m.visible || m.overlay == nullptr) {
    return;
  }

  if (state.ota.downloading) {
    m.installing = true;
    set_progress_visible(m, false);
    set_label_text(m.status, "Установка…");
    set_text_role_if_changed(m.status, UiColorRole::Muted);
    lv_obj_add_state(m.update_button, LV_STATE_DISABLED);
  } else if (m.installing) {
    set_progress_visible(m, false);
    if (state.ota.error) {
      set_label_text_safe(
          m.status,
          state.ota.status[0] != '\0' ? state.ota.status
                                      : "Ошибка обновления");
      set_text_role_if_changed(m.status, UiColorRole::Red);
    } else {
      if (state.ota.status[0] != '\0') {
        set_label_text_safe(m.status, state.ota.status);
      } else {
        set_label_text(m.status, "Обновление завершено");
      }
      set_text_role_if_changed(m.status, UiColorRole::Muted);
    }
    m.installing = false;
    lv_obj_remove_state(m.update_button, LV_STATE_DISABLED);
  }
}

}  // namespace ui
}  // namespace tablo
