#include "menus/more/language/view.h"
#include "ui/controls.h"

#include <stdio.h>

static lv_obj_t * zone_times[ZONE_COUNT];

static void update_clock(void)
{
    const settings_model_t * m = &setting_ui.model;
    const clock_info_t * info  = &m->data.clock;
    char text[40];
    if(m->clock.detail && m->tile == CLOCK_ZONE) {
        for(unsigned i = 0; i < ZONE_COUNT; i++) {
            bool ok = clock_text(info, i, m->clock.instant, m->clock.twelve, text);
            lv_label_set_text(zone_times[i], ok ? text : info->available[i] ? "时间不可用" : "缺少时区数据");
        }
    } else if(!m->clock.detail) {
        unsigned zone = info->local_zone;
        bool local    = zone < ZONE_COUNT && info->available[zone];
        if(clock_text(info, local ? zone : ZONE_UTC, m->clock.instant, m->clock.twelve, text))
            lv_label_set_text_fmt(setting_ui.status, "%s  ·  %s", text, local ? clock_zone_name(zone) : "UTC");
        else
            lv_label_set_text(setting_ui.status, info->mode == CLOCK_PROBING ? "正在读取…" : "时间不可用");
    }
}

/* Keep pointer targets alive while seconds advance. */
bool clock_refresh(void)
{
    const settings_model_t * m = &setting_ui.model;
    if(m->page != PAGE_LANGUAGE || !m->data.clock.mode || m->data.info_changed) return false;
    update_clock();
    return true;
}

static lv_obj_t * fact(lv_obj_t * panel, int i, const char * label, const char * value)
{
    lv_obj_t * row = ui_box(panel, 0, 41 * i, 402, 41, 0, NO_FILL);
    if(i) ui_box(row, 13, 0, 376, 1, 0, 0x303136);
    ui_text_at(row, label, base_font_16, WHITE, LV_ALIGN_LEFT_MID, 14, 0);
    return ui_text_at(row, value, base_font_16, MUTED, LV_ALIGN_RIGHT_MID, -14, 0);
}

static void detail(const settings_model_t * m)
{
    const clock_info_t * info = &m->data.clock;
    bool zones                = m->tile == CLOCK_ZONE;
    lv_obj_add_flag(setting_ui.nav_keys, LV_OBJ_FLAG_HIDDEN);
    lv_label_set_text(setting_ui.hint_enter, zones ? "切换时制" : "返回");
    lv_label_set_text(setting_ui.title, m->tile == CLOCK_LANGUAGE  ? "语言和时间  /  界面语言"
                                        : m->tile == CLOCK_NETWORK ? "语言和时间  /  校时状态"
                                                                   : "语言和时间  /  时间对照");
    lv_obj_t * panel = ui_box(setting_ui.body, 122, 0, 402, 123, 11, PANEL);
    if(zones) {
        lv_label_set_text_fmt(setting_ui.status, "本机时区  ·  %s", clock_zone_name(info->local_zone));
        for(unsigned i = 0; i < ZONE_COUNT; i++) {
            zone_times[i] = fact(panel, i, clock_zone_name(i), "");
            if(i == info->local_zone) lv_obj_set_style_text_color(zone_times[i], lv_color_hex(CONNECTED), 0);
        }
        lv_obj_t * button = ui_box(setting_ui.body, 122, 130, 402, 41, 10, PANEL);
        ui_radio_focus(button, 10);
        ui_clickable(button, ui_click_key, NAV_ENTER);
        ui_center(button, m->clock.twelve ? "预览 24 小时制" : "预览 12 小时制", base_font_16, WHITE, 0, 0);
        update_clock();
        return;
    }
    ui_clickable(panel, ui_click_key, NAV_BACK);
    const char * hint;
    if(m->tile == CLOCK_LANGUAGE) {
        fact(panel, 0, "桌面应用名称", clock_language(info));
        fact(panel, 1, "设置界面", "简体中文");
        fact(panel, 2, "桌面语言来源",
             info->desktop == LANGUAGE_UNKNOWN ? "无法确认"
             : info->factory                   ? "出厂配置"
                                               : "桌面配置");
        hint = "当前版本仅显示语言信息";
    } else {
        fact(panel, 0, "网络校时进程", clock_process(info));
        fact(panel, 1, "内核时钟",
             info->kernel_sync == OBS_YES  ? "未报告失步"
             : info->kernel_sync == OBS_NO ? "未同步"
                                           : "未知");
        fact(panel, 2, "硬件时钟 RTC", info->rtc == OBS_YES ? "已检测到" : info->rtc == OBS_NO ? "未检测到" : "未知");
        hint               = "未核实上游同步结果";
        lv_obj_t * refresh = ui_box(setting_ui.body, 425, 130, 99, 38, 9, PANEL);
        ui_key_face(refresh, "R", base_font_14, 8, 8, 28);
        ui_text_at(refresh, "刷新", base_font_16, WHITE, LV_ALIGN_LEFT_MID, 46, 0);
        ui_clickable(refresh, ui_click_key, NAV_SCAN);
    }
    ui_text_at(setting_ui.body, hint, base_font_14, MUTED, LV_ALIGN_TOP_LEFT, 136, 137);
}

void clock_show(void)
{
    const settings_model_t * m = &setting_ui.model;
    ui_radio_heading("更多设置  /  语言和时间", "", m->backend->stage ? "本机信息" : "模拟数据", MUTED);
    lv_obj_set_style_text_font(setting_ui.status, base_font_14, 0);
    lv_obj_set_style_text_color(setting_ui.status, lv_color_hex(MUTED), 0);
    if(m->clock.detail) {
        detail(m);
        return;
    }
    ui_pairs_t rows;
    ui_pairs_create(&rows, -1);
    ui_pairs_focus(&rows, m->tile);
    for(int i = 0; i < TILE_COUNT; i++) {
        char scratch[16];
        ui_text_at(rows.line[i], settings_value(m, i, scratch), base_font_16, MUTED, LV_ALIGN_RIGHT_MID, -38, 0);
        ui_text_at(rows.line[i], i == CLOCK_FORMAT ? LV_SYMBOL_REFRESH : LV_SYMBOL_RIGHT, &lv_font_montserrat_12,
                   i == m->tile ? WHITE : MUTED, LV_ALIGN_RIGHT_MID, -14, 0);
    }
    lv_label_set_text(setting_ui.hint_enter, m->tile == CLOCK_FORMAT ? "切换"
                                             : m->tile == CLOCK_ZONE ? "对照"
                                                                     : "详情");
    update_clock();
}
