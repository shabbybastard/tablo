#include "setup_screen.h"

#include <cstdio>

#include "core/platform.h"
#include "theme.h"
#include "ui_theme.h"
#include "widgets.h"

namespace tablo {
namespace ui {
namespace {
constexpr int32_t kSetupHeaderHeight = 34;
constexpr int32_t kSetupBackWidth = 96;
constexpr int32_t kChoiceHeight = 88;
constexpr int32_t kHeadingGap = 2;
constexpr int32_t kHeadingHeight =
    UI_METRIC_LINE_H + kHeadingGap + UI_CAPTION_LINE_H;


void set_hidden(lv_obj_t* object, bool hidden) {
  if (object == nullptr) {
    return;
  }
  if (hidden) {
    lv_obj_add_flag(object, LV_OBJ_FLAG_HIDDEN);
  } else {
    remove_flags(object, LV_OBJ_FLAG_HIDDEN);
  }
}

void choose_wifi_cb(lv_event_t*) {
  platform().requestAction(PlatformAction::SetupChooseWifi);
}

void choose_sd_cb(lv_event_t*) {
  platform().requestAction(PlatformAction::SetupChooseSd);
}

void back_cb(lv_event_t*) {
  platform().requestAction(PlatformAction::SetupBack);
}

/* ----------------------------------------------------------- flex helpers */

lv_obj_t* make_back_button(lv_obj_t* parent) {
  lv_obj_t* button = lv_button_create(parent);
  lv_obj_remove_style_all(button);
  lv_obj_add_style(button, &theme().button_ghost, 0);
  lv_obj_add_style(button, &theme().button_ghost_pressed, LV_STATE_PRESSED);
  lv_obj_set_style_shadow_width(button, 0, 0);
  lv_obj_set_size(button, kSetupBackWidth, UI_TOUCH_MIN);
  remove_flags(button, LV_OBJ_FLAG_SCROLLABLE);
  lv_obj_add_event_cb(button, back_cb, LV_EVENT_CLICKED, nullptr);

  lv_obj_t* label = make_label(button, "Назад", nullptr);
  lv_obj_set_style_text_font(label, UI_FONT_BODY, 0);
  set_text_role(label, UiColorRole::Muted);
  lv_obj_set_size(label, LV_SIZE_CONTENT, LV_SIZE_CONTENT);
  lv_obj_center(label);
  return button;
}

/** Full-width choice tile: title, subtitle and a chevron. */
lv_obj_t* make_choice_button(lv_obj_t* parent, const char* title,
                             const char* subtitle, lv_event_cb_t callback) {
  lv_obj_t* button = lv_button_create(parent);
  lv_obj_remove_style_all(button);
  lv_obj_add_style(button, &theme().button_ghost, 0);
  lv_obj_add_style(button, &theme().button_ghost_pressed, LV_STATE_PRESSED);
  lv_obj_set_style_shadow_width(button, 0, 0);
  lv_obj_set_style_pad_all(button, UI_CARD_PAD, 0);
  lv_obj_set_style_pad_all(button, UI_CARD_PAD, LV_STATE_PRESSED);
  lv_obj_set_size(button, LV_PCT(100), kChoiceHeight);
  remove_flags(button, LV_OBJ_FLAG_SCROLLABLE);
  lv_obj_add_event_cb(button, callback, LV_EVENT_CLICKED, nullptr);
  lv_obj_set_layout(button, LV_LAYOUT_FLEX);
  lv_obj_set_flex_flow(button, LV_FLEX_FLOW_ROW);
  lv_obj_set_flex_align(button, LV_FLEX_ALIGN_SPACE_BETWEEN,
                        LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_START);

  lv_obj_t* texts = make_flex_column(button, UI_GAP_INLINE);
  lv_obj_set_width(texts, 0);
  lv_obj_set_flex_grow(texts, 1);

  lv_obj_t* title_label = make_label(texts, title, nullptr);
  lv_obj_set_style_text_font(title_label, UI_FONT_BODY, 0);
  set_text_role(title_label, UiColorRole::Text);
  lv_obj_set_width(title_label, LV_PCT(100));
  lv_label_set_long_mode(title_label, LV_LABEL_LONG_MODE_DOTS);

  lv_obj_t* subtitle_label = make_label(texts, subtitle, nullptr);
  lv_obj_set_style_text_font(subtitle_label, UI_FONT_CAPTION, 0);
  set_text_role(subtitle_label, UiColorRole::Muted);
  lv_obj_set_width(subtitle_label, LV_PCT(100));
  lv_label_set_long_mode(subtitle_label, LV_LABEL_LONG_MODE_DOTS);

  lv_obj_t* chevron = make_label(button, ">", nullptr);
  lv_obj_set_style_text_font(chevron, UI_FONT_METRIC, 0);
  set_text_role(chevron, UiColorRole::Accent);
  lv_obj_set_size(chevron, LV_SIZE_CONTENT, LV_SIZE_CONTENT);

  return button;
}

}  // namespace

void setup_screen_create(SetupScreen& s) {
  lv_obj_t* screen = ui_screen();
  s.screen = screen;

  lv_obj_t* header = make_flex_row(screen, UI_GAP);
  lv_obj_set_size(header, LV_PCT(100), kSetupHeaderHeight);
  lv_obj_set_flex_align(header, LV_FLEX_ALIGN_SPACE_BETWEEN,
                        LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);

  lv_obj_t* brand_row = make_flex_row(header, UI_GAP_INLINE);
  lv_obj_set_size(brand_row, LV_SIZE_CONTENT, LV_SIZE_CONTENT);
  lv_obj_set_flex_align(brand_row, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_END,
                        LV_FLEX_ALIGN_START);

  s.brand = make_label(brand_row, "tablo", nullptr);
  lv_obj_set_style_text_font(s.brand, UI_FONT_BODY, 0);
  set_text_role(s.brand, UiColorRole::Muted);
  lv_obj_set_size(s.brand, LV_SIZE_CONTENT, LV_SIZE_CONTENT);

  s.version = make_label(brand_row, "", nullptr);
  lv_obj_set_style_text_font(s.version, UI_FONT_CAPTION, 0);
  set_text_role(s.version, UiColorRole::MutedDim);
  lv_obj_set_size(s.version, LV_SIZE_CONTENT, LV_SIZE_CONTENT);

  s.back_button = make_back_button(header);

  lv_obj_t* heading = make_flex_column(screen, kHeadingGap);
  lv_obj_set_size(heading, LV_PCT(100), kHeadingHeight);

  s.title = make_label(heading, "Первая настройка", nullptr);
  lv_obj_set_style_text_font(s.title, UI_FONT_METRIC, 0);
  set_text_role(s.title, UiColorRole::Text);
  lv_obj_set_size(s.title, LV_PCT(100), UI_METRIC_LINE_H);
  lv_label_set_long_mode(s.title, LV_LABEL_LONG_MODE_DOTS);

  s.subtitle = make_caption(heading, "Выберите способ подключения");
  lv_obj_set_size(s.subtitle, LV_PCT(100), UI_CAPTION_LINE_H);
  lv_label_set_long_mode(s.subtitle, LV_LABEL_LONG_MODE_DOTS);

  lv_obj_t* body = make_flex_column(screen, UI_GAP);
  lv_obj_set_width(body, LV_PCT(100));

  s.wifi_button = make_choice_button(body, "Настроить Wi-Fi",
                                     "Точка доступа и настройка с телефона",
                                     choose_wifi_cb);
  s.sd_button = make_choice_button(body, "Конфиг с microSD",
                                   "Вставьте карту с tablo-config.json",
                                   choose_sd_cb);

  s.info_card = make_flex_card(body);
  lv_obj_set_size(s.info_card, LV_PCT(100), LV_SIZE_CONTENT);
  set_hidden(s.info_card, true);

  s.info_title = make_caption(s.info_card, "microSD");
  lv_obj_set_size(s.info_title, LV_PCT(100), UI_CAPTION_LINE_H);
  lv_label_set_long_mode(s.info_title, LV_LABEL_LONG_MODE_DOTS);

  s.info_value = make_label(s.info_card, "", nullptr);
  lv_obj_set_style_text_font(s.info_value, UI_FONT_METRIC, 0);
  set_text_role(s.info_value, UiColorRole::Accent);
  lv_obj_set_size(s.info_value, LV_PCT(100), UI_METRIC_LINE_H);
  lv_label_set_long_mode(s.info_value, LV_LABEL_LONG_MODE_DOTS);

  s.info_line1 = make_label(s.info_card, "", nullptr);
  lv_obj_set_style_text_font(s.info_line1, UI_FONT_CAPTION, 0);
  set_text_role(s.info_line1, UiColorRole::Muted);
  lv_obj_set_size(s.info_line1, LV_PCT(100), LV_SIZE_CONTENT);
  lv_label_set_long_mode(s.info_line1, LV_LABEL_LONG_MODE_WRAP);

  s.info_line2 = make_label(s.info_card, "", nullptr);
  lv_obj_set_style_text_font(s.info_line2, UI_FONT_CAPTION, 0);
  set_text_role(s.info_line2, UiColorRole::Muted);
  lv_obj_set_size(s.info_line2, LV_PCT(100), LV_SIZE_CONTENT);
  lv_label_set_long_mode(s.info_line2, LV_LABEL_LONG_MODE_WRAP);

  ui_spacer(screen);

  s.status = make_label(screen, "", nullptr);
  lv_obj_set_style_text_font(s.status, UI_FONT_BODY, 0);
  set_text_role(s.status, UiColorRole::Muted);
  lv_obj_set_size(s.status, LV_PCT(100), LV_SIZE_CONTENT);
  lv_label_set_long_mode(s.status, LV_LABEL_LONG_MODE_WRAP);

  s.hint = make_label(screen, "", nullptr);
  lv_obj_set_style_text_font(s.hint, UI_FONT_CAPTION, 0);
  set_text_role(s.hint, UiColorRole::MutedDim);
  lv_obj_set_size(s.hint, LV_PCT(100), LV_SIZE_CONTENT);
  lv_label_set_long_mode(s.hint, LV_LABEL_LONG_MODE_WRAP);
}

void setup_screen_update(SetupScreen& s, const AppState& state) {
  if (s.screen == nullptr) {
    return;
  }
  const SetupInfo& setup = state.setup;

  char version[32];
  if (state.fw_version[0] != '\0') {
    std::snprintf(version, sizeof(version), "v%s", state.fw_version);
  } else {
    std::snprintf(version, sizeof(version), "v-");
  }
  set_label_text_safe(s.version, version);

  const bool choice = setup.mode == SetupMode::Choice || setup.mode == SetupMode::None;
  const bool wifi = setup.mode == SetupMode::Wifi;
  const bool sd = setup.mode == SetupMode::Sd;

  set_hidden(s.wifi_button, !choice);
  set_hidden(s.sd_button, !choice);
  set_hidden(s.info_card, choice);
  set_hidden(s.back_button, !sd);
  set_hidden(s.version, sd);

  if (choice) {
    set_label_text(s.title, "Первая настройка");
    set_label_text(s.subtitle, "Выберите способ подключения");
  } else if (wifi) {
    set_label_text(s.title, "Настройка Wi-Fi");
    set_label_text(s.subtitle, "Подключитесь к точке доступа платы");
  } else {
    set_label_text(s.title, "Конфиг с microSD");
    set_label_text(s.subtitle, "Горячая замена карты поддерживается");
  }

  if (wifi) {
    set_label_text(s.info_title, "Точка доступа");
    set_label_text_safe(s.info_value,
                        setup.ap_ssid[0] != '\0' ? setup.ap_ssid : "tablo-XXXX");
    char line[96];
    std::snprintf(line, sizeof(line), "Пароль: %s",
                  setup.ap_password[0] != '\0' ? setup.ap_password : "на экране/в UART");
    set_label_text_safe(s.info_line1, line);
    set_label_text(s.info_line2,
                   "Откройте http://192.168.4.1 и сохраните настройки.");
  } else if (sd) {
    set_label_text(s.info_title, "Карта памяти");
    if (setup.card_mounted) {
      set_label_text(s.info_value, "Карта подключена");
      set_label_text(s.info_line1, "Основной файл: tablo-config.json");
      set_label_text(s.info_line2,
                     "Если конфига нет, плата запишет tablo-config.example.json.");
    } else if (setup.card_present) {
      set_label_text(s.info_value, "Карта не распознана");
      set_label_text(s.info_line1, "Нужна карта FAT32 и исправный слот.");
      set_label_text(s.info_line2,
                     "Извлеките и вставьте карту снова — без перезагрузки.");
    } else {
      set_label_text(s.info_value, "Карта не найдена");
      set_label_text(s.info_line1, "Вставьте microSD с tablo-config.json.");
      set_label_text(s.info_line2,
                     "Можно вставить пустую карту: плата запишет шаблон.");
    }
  }

  if (setup.status[0] != '\0') {
    set_label_text_safe(s.status, setup.status);
  } else if (choice) {
    set_label_text(s.status,
                   "Wi-Fi настраивается с телефона. Конфиг с карты применяется "
                   "автоматически после проверки.");
  } else {
    set_label_text(s.status, "");
  }

  if (setup.hint[0] != '\0') {
    set_label_text_safe(s.hint, setup.hint);
  } else if (choice) {
    set_label_text(s.hint, "После сохранения настроек плата перезагрузится.");
  } else if (sd) {
    set_label_text(s.hint,
                   "Карту можно извлекать и вставлять на горячую. После "
                   "заполнения шаблона переименуйте его в tablo-config.json.");
  } else {
    set_label_text(s.hint, "Не выключайте питание во время сохранения.");
  }
}

}  // namespace ui
}  // namespace tablo
