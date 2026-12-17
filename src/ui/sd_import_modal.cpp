#include "sd_import_modal.h"

#include "core/platform.h"
#include "theme.h"
#include "ui_theme.h"
#include "widgets.h"

namespace tablo {
namespace ui {
namespace {

void dismiss_cb(lv_event_t* event) {
  auto* modal = static_cast<SdImportModal*>(lv_event_get_user_data(event));
  if (modal != nullptr) {
    sd_import_modal_hide(*modal);
  }
  platform().requestAction(PlatformAction::SdImportDismiss);
}

void apply_cb(lv_event_t* event) {
  auto* modal = static_cast<SdImportModal*>(lv_event_get_user_data(event));
  if (modal == nullptr || modal->applying) {
    return;
  }
  modal->applying = true;
  lv_obj_add_state(modal->apply_button, LV_STATE_DISABLED);
  set_label_text(modal->status, "Применение настроек...");
  platform().requestAction(PlatformAction::SdImportApply);
}

}  // namespace

void sd_import_modal_create(SdImportModal& m) {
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

  m.icon_label = make_label(m.icon, "SD", nullptr);
  lv_obj_set_style_text_font(m.icon_label, UI_FONT_BODY, 0);
  set_text_role(m.icon_label, UiColorRole::DarkText);
  lv_obj_center(m.icon_label);

  m.title = make_label(m.panel, "Настройки на microSD", nullptr);
  lv_obj_set_style_text_font(m.title, UI_FONT_METRIC, 0);
  set_text_role(m.title, UiColorRole::Text);
  lv_obj_set_style_text_align(m.title, LV_TEXT_ALIGN_CENTER, 0);
  lv_obj_set_size(m.title, LV_PCT(100), UI_METRIC_LINE_H);
  lv_label_set_long_mode(m.title, LV_LABEL_LONG_MODE_DOTS);

  m.file = make_label(m.panel, "tablo-config.json", nullptr);
  lv_obj_set_style_text_font(m.file, UI_FONT_CAPTION, 0);
  set_text_role(m.file, UiColorRole::Accent);
  lv_obj_set_style_text_align(m.file, LV_TEXT_ALIGN_CENTER, 0);
  lv_obj_set_size(m.file, LV_PCT(100), UI_CAPTION_LINE_H);
  lv_label_set_long_mode(m.file, LV_LABEL_LONG_MODE_DOTS);

  m.status = make_label(m.panel, "", nullptr);
  lv_obj_set_style_text_font(m.status, UI_FONT_CAPTION, 0);
  set_text_role(m.status, UiColorRole::Muted);
  lv_obj_set_style_text_align(m.status, LV_TEXT_ALIGN_CENTER, 0);
  lv_obj_set_width(m.status, LV_PCT(100));
  lv_label_set_long_mode(m.status, LV_LABEL_LONG_MODE_WRAP);

  lv_obj_t* buttons = ui_btn_row(m.panel);
  ui_button(buttons, "Позже", false, dismiss_cb, &m, true, &m.later_label);
  m.apply_button = ui_button(buttons, "Применить", true, apply_cb, &m);
}

void sd_import_modal_show(SdImportModal& m, const SdImportInfo& info) {
  if (m.overlay == nullptr) {
    return;
  }
  m.applying = info.applying;
  m.invalid = info.invalid;
  m.event_id = info.event_id;

  if (info.invalid) {
    set_label_text(m.title, "Ошибка конфига");
    set_label_text_safe(
        m.status, info.error[0] != '\0' ? info.error
                                         : "Конфиг не прошёл проверку.");
    lv_obj_add_flag(m.apply_button, LV_OBJ_FLAG_HIDDEN);
    set_label_text(m.later_label, "Закрыть");
    lv_obj_remove_state(m.apply_button, LV_STATE_DISABLED);
  } else {
    set_label_text(m.title, "Настройки на microSD");
    set_label_text(m.status,
                   "Найден конфиг. Применить настройки и перезагрузить плату?");
    remove_flags(m.apply_button, LV_OBJ_FLAG_HIDDEN);
    set_label_text(m.later_label, "Позже");
    lv_obj_remove_state(m.apply_button, LV_STATE_DISABLED);
  }

  if (info.file[0] != '\0') {
    set_label_text_safe(m.file, info.file);
  } else {
    set_label_text(m.file, "tablo-config.json");
  }

  set_bg_role(m.icon, info.invalid ? UiColorRole::Amber : UiColorRole::Accent);
  set_text_role(m.icon_label, UiColorRole::DarkText);

  remove_flags(m.overlay, LV_OBJ_FLAG_HIDDEN);
  lv_obj_move_to_index(m.overlay, -1);
  m.visible = true;
}

void sd_import_modal_hide(SdImportModal& m) {
  if (m.overlay == nullptr) {
    return;
  }
  lv_obj_add_flag(m.overlay, LV_OBJ_FLAG_HIDDEN);
  m.visible = false;
}

void sd_import_modal_update(SdImportModal& m, const SdImportInfo& info) {
  if (!m.visible || m.overlay == nullptr) {
    return;
  }
  if (!info.pending && !info.invalid) {
    sd_import_modal_hide(m);
    return;
  }
  if (info.applying && !m.applying) {
    m.applying = true;
    lv_obj_add_state(m.apply_button, LV_STATE_DISABLED);
    set_label_text(m.status, "Применение настроек...");
  }
}

}  // namespace ui
}  // namespace tablo
