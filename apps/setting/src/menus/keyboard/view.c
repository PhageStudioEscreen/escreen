#include "ui/controls.h"

static lv_obj_t *pager, *dots[KEYBOARD_PAGES];
static const char * const titles[] = {"设备信息", "接口信息", "功能支持", "通信统计"};

static void reset(void)
{
    lv_obj_add_flag(pager, LV_OBJ_FLAG_HIDDEN);
}

static void create(lv_obj_t * root)
{
    pager = ui_box(root, 14, 208, 400, 30, 0, NO_FILL);
    for(int i = 0; i < 2; i++) {
        lv_obj_t * key =
            ui_key_face(pager, i ? LV_SYMBOL_RIGHT : LV_SYMBOL_LEFT, &lv_font_montserrat_12, 35 * i, 4, 29);
        ui_clickable(key, ui_click_key, i ? NAV_RIGHT : NAV_LEFT);
    }
    ui_text_at(pager, "翻页", base_font_14, MUTED, LV_ALIGN_LEFT_MID, 70, 0);
    for(int i = 0; i < KEYBOARD_PAGES; i++) {
        lv_obj_t * target = ui_box(pager, 194 + 30 * i, 0, 30, 30, 0, NO_FILL);
        ui_clickable(target, ui_click_item, KEYBOARD_TAB_BASE + i);
        dots[i] = ui_box(target, 0, 0, 7, 7, 4, AZURE);
        ui_accent_gradient(dots[i], LV_GRAD_DIR_HOR);
        lv_obj_center(dots[i]);
    }
    reset();
}

static void swipe(lv_event_t * event)
{
    static lv_point_t start;
    lv_indev_t * pointer = lv_indev_active();
    if(!pointer || setting_ui.dirty) return;
    if(lv_event_get_code(event) == LV_EVENT_PRESSED) {
        lv_indev_get_point(pointer, &start);
        return;
    }
    lv_point_t end;
    lv_indev_get_point(pointer, &end);
    int dx = end.x - start.x;
    if(LV_ABS(dx) < 32 || LV_ABS(dx) <= LV_ABS(end.y - start.y)) return;
    setting_ui.dirty = settings_input(&setting_ui.model, dx < 0 ? NAV_RIGHT : NAV_LEFT);
}

static void features(const keyboard_info_t * info)
{
    ui_pairs_t rows;
    ui_pairs_create(&rows, UI_PAIRS_READONLY);
    for(int row = 0; row < TILE_COUNT; row++) {
        lv_obj_t * line = rows.line[row];
        ui_box(line, 200, 10, 1, 21, 0, 0x35363d);
        ui_text_at(line, keyboard_feature_names[2 * row + 1], base_font_16, WHITE, LV_ALIGN_LEFT_MID, 216, 0);
        for(int col = 0; col < 2; col++) {
            bool known          = info->reports.known;
            bool supported      = known && info->reports.supported[2 * row + col];
            const char * symbol = !known ? "?" : supported ? LV_SYMBOL_OK : LV_SYMBOL_MINUS;
            ui_text_at(line, symbol, &lv_font_montserrat_16, supported ? 0x7addb6 : MUTED, LV_ALIGN_RIGHT_MID,
                       col ? -16 : -217, 0);
        }
    }
}

static void menu_show(void)
{
    const settings_model_t * m = &setting_ui.model;
    char scratch[SETTINGS_SUMMARY_SIZE];
    lv_label_set_text(setting_ui.status, settings_summary(m, scratch));
    lv_obj_add_flag(setting_ui.nav_keys, LV_OBJ_FLAG_HIDDEN);
    lv_label_set_text(setting_ui.hint_enter, "进入");

    lv_obj_t * side = ui_box(setting_ui.body, 12, 0, 102, BODY_H, 0, NO_FILL);
    ui_clickable(side, ui_click_key, NAV_BACK);
    ui_icon(side, m->home, 51, BODY_H / 2, RADIO_ICON);
    lv_obj_t * line = ui_box(setting_ui.body, 122, 0, 402, 41, 10, PANEL);
    ui_radio_focus(line, 10);
    ui_text_at(line, settings_item(m, 0).label, base_font_16, WHITE, LV_ALIGN_LEFT_MID, 14, 0);
    ui_text_at(line, LV_SYMBOL_RIGHT, &lv_font_montserrat_12, MUTED, LV_ALIGN_RIGHT_MID, -15, 0);
    ui_clickable(line, ui_click_item, 0);
}

static void details_show(void)
{
    const settings_model_t * m   = &setting_ui.model;
    const keyboard_info_t * info = &m->keyboard.info;
    int page                     = m->keyboard.page;
    bool present                 = info->state == KBD_ENUMERATED;
    ui_footer(false, true);
    lv_obj_remove_flag(pager, LV_OBJ_FLAG_HIDDEN);
    for(int i = 0; i < KEYBOARD_PAGES; i++) {
        lv_obj_set_width(dots[i], i == page ? 21 : 7);
        lv_obj_set_style_opa(dots[i], i == page ? LV_OPA_COVER : LV_OPA_40, 0);
    }
    lv_label_set_text_fmt(setting_ui.title, "键盘  /  %s", titles[page]);
    const char * demo = info->simulated ? "模拟  ·  " : "";
    if(page == KEYBOARD_STATS && present && !info->count_valid[KBD_ERRORS] && !info->count_valid[KBD_TIMEOUTS] &&
       !info->count_valid[KBD_REENUMERATIONS])
        lv_label_set_text(setting_ui.status, "驱动未提供计数");
    else if(page == KEYBOARD_STATS && present && info->baudrate)
        lv_label_set_text_fmt(setting_ui.status, "%s%u baud  ·  8N1", demo, info->baudrate);
    else if(page == KEYBOARD_FEATURES && present)
        lv_label_set_text_fmt(setting_ui.status, "%s%s", demo, info->reports.known ? "HID 描述符声明" : "描述符不可用");
    else
        lv_label_set_text_fmt(setting_ui.status, "%sUART-HID%s%s", demo, *info->hidraw ? "  ·  " : "", info->hidraw);
    lv_obj_t * side = ui_box(setting_ui.body, 12, 0, 102, BODY_H, 0, NO_FILL);
    ui_clickable(side, ui_click_key, NAV_BACK);
    lv_obj_t * icon = ui_icon(side, m->home, 51, 62, RADIO_ICON);
    if(!present) lv_obj_set_style_opa(icon, LV_OPA_50, 0);
    const char * state = present ? "已枚举" : info->state == KBD_UNAVAILABLE ? "状态未知" : "未枚举";
    ui_center(side, state, base_font_16, present ? 0x7addb6 : MUTED, 0, 42);
    if(!present && (info->state != KBD_NOT_ENUMERATED || page != KEYBOARD_LINK)) {
        lv_obj_t * panel     = ui_box(setting_ui.body, 122, 0, 402, BODY_H, 12, PANEL);
        const char * message = info->state == KBD_AMBIGUOUS      ? "检测到多个键盘接口"
                               : info->state == KBD_NO_INTERFACE ? "未检测到 UART-HID 接口"
                               : info->state == KBD_UNAVAILABLE  ? "无法读取键盘信息"
                                                                 : "等待键盘枚举";
        ui_center(panel, message, base_font_18, MUTED, 0, 0);
    } else if(page == KEYBOARD_FEATURES) {
        features(info);
    } else {
        ui_pairs_t rows;
        ui_pairs_create(&rows, UI_PAIRS_READONLY);
        for(int i = 0; i < TILE_COUNT; i++) {
            char text[16];
            lv_obj_t * label = ui_text_at(rows.line[i], settings_value(m, i, text), base_font_16,
                                          page == KEYBOARD_STATS && i == 3 ? WHITE : MUTED, LV_ALIGN_RIGHT_MID, -14, 0);
            lv_obj_set_style_max_width(label, i == 3 ? 205 : 250, 0);
            lv_label_set_long_mode(label, LV_LABEL_LONG_SCROLL_CIRCULAR);
        }
    }
    lv_obj_t * surface = ui_box(setting_ui.body, 122, 0, 402, BODY_H, 0, NO_FILL);
    lv_obj_add_flag(surface, LV_OBJ_FLAG_CLICKABLE | LV_OBJ_FLAG_PRESS_LOCK);
    lv_obj_add_event_cb(surface, swipe, LV_EVENT_PRESSED, NULL);
    lv_obj_add_event_cb(surface, swipe, LV_EVENT_RELEASED, NULL);
}

const settings_view_t keyboard_view         = {.show = menu_show};
const settings_view_t keyboard_details_view = {.create = create, .show = details_show, .reset = reset};
