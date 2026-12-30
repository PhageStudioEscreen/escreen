#include "menus/more/language/view.h"
#include "ui/controls.h"

static lv_obj_t * zone_times[ZONE_COUNT];

static void update_clock(void)
{
    const settings_model_t * m = &setting_ui.model;
    const clock_info_t * info  = &m->data.clock;
    const clock_page_t * c     = &m->clock;
    bool zones                 = c->detail && m->tile == CLOCK_ZONE;
    if(c->detail && !zones) return;
    char text[40];
    unsigned zone = zones ? c->zone : clock_effective(m);
    if(zones) {
        for(unsigned i = 0; i < ZONE_COUNT; i++) {
            bool ok = clock_text(info, i, c->instant, c->twelve, text);
            lv_label_set_text(zone_times[i], ok ? text + 12 : "缺少时区数据");
        }
    }
    const char * notice = clock_notice(m);
    /* In read-only mode the row/button carries the reason. Keep the live
     * observed time and date visible, including during zone comparisons. */
    if(!c->job && (!c->known || (!c->base.writable && c->base.applied))) notice = NULL;
    if(notice) {
        ui_network_status(notice, c->job ? BLUE : c->notice_ms ? 0x7addb6 : CONNECTED);
    } else if(clock_text(info, zone, c->instant, c->twelve, text)) {
        lv_label_set_text_fmt(setting_ui.status, "%s%s", zones ? "预览  " : "", text);
    } else if(!zones && clock_text(info, ZONE_UTC, c->instant, c->twelve, text)) {
        lv_label_set_text_fmt(setting_ui.status, "%s  ·  UTC", text);
    } else
        lv_label_set_text(setting_ui.status, info->mode == CLOCK_PROBING ? "正在读取…" : "时间不可用");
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

static void choose_zone(lv_event_t * event)
{
    if(setting_ui.dirty) return;
    int id               = (int)(intptr_t)lv_event_get_user_data(event);
    settings_model_t * m = &setting_ui.model;
    unsigned before      = m->clock.zone;
    if(settings_select(m, id)) {
        if(before != m->clock.zone) m->data.feedback = FEEDBACK_KEY;
        setting_ui.dirty = true;
    }
}

static void zone_picker(const settings_model_t * m)
{
    const clock_page_t * c                       = &m->clock;
    static const char * const labels[ZONE_COUNT] = {"UTC（UTC+0）", "北京 / 上海（UTC+8）", "东京（UTC+9）"};
    lv_label_set_text(setting_ui.title, "语言和时间  /  时区");
    lv_label_set_text(setting_ui.hint_back, "取消");
    bool writable   = clock_writable(m);
    bool valid      = c->zone < ZONE_COUNT && m->data.clock.available[c->zone];
    unsigned active = clock_effective(m);
    for(int row = 0; row < ZONE_COUNT; row++) {
        unsigned id     = clock_order[row];
        lv_obj_t * line = ui_box(setting_ui.body, 122, 42 * row, 402, 39, 10, PANEL);
        if(c->zone == id) ui_radio_focus(line, 10);
        ui_clickable(line, choose_zone, CLOCK_CHOICE + row);
        if(id == active) ui_text_at(line, LV_SYMBOL_OK, &lv_font_montserrat_14, CONNECTED, LV_ALIGN_LEFT_MID, 12, 0);
        ui_text_at(line, labels[id], base_font_16, WHITE, LV_ALIGN_LEFT_MID, 37, 0);
        zone_times[id] =
            ui_text_at(line, "", base_font_16, id == active ? CONNECTED : MUTED, LV_ALIGN_RIGHT_MID, -14, 0);
    }
    lv_obj_t * button = ui_box(setting_ui.body, 122, 130, 402, 41, 10, 0x252936);
    bool enabled      = !c->job && (!writable || valid);
    if(enabled) ui_clickable(button, ui_click_key, NAV_ENTER);
    const char * label = c->job                                 ? "处理中…"
                         : !writable                            ? "只读 · 重新读取"
                         : !valid                               ? "缺少时区数据"
                         : c->zone == active && c->base.applied ? "返回"
                                                                : "确认时区";
    if(!c->known && !c->job && c->notice)
        lv_label_set_text_fmt(ui_center(button, "", base_font_16, CONNECTED, 0, 0), "%s · 重新读取", c->notice);
    else
        ui_center(button, label, base_font_16, enabled ? WHITE : MUTED, 0, 0);
    lv_label_set_text(setting_ui.hint_enter, writable ? "确认" : "刷新");
    if(c->job) ui_footer(false, true);
    update_clock();
}

static void detail(const settings_model_t * m)
{
    const clock_info_t * info = &m->data.clock;
    if(m->tile == CLOCK_ZONE) {
        zone_picker(m);
        return;
    }
    lv_obj_add_flag(setting_ui.nav_keys, LV_OBJ_FLAG_HIDDEN);
    lv_label_set_text(setting_ui.hint_enter, "返回");
    lv_label_set_text(setting_ui.title,
                      m->tile == CLOCK_LANGUAGE ? "语言和时间  /  界面语言" : "语言和时间  /  校时状态");
    lv_obj_t * panel = ui_box(setting_ui.body, 122, 0, 402, 123, 11, PANEL);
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
    const clock_page_t * c = &m->clock;
    ui_pairs_t rows;
    ui_pairs_create(&rows, -1);
    ui_pairs_focus(&rows, m->tile);
    for(int i = 0; i < TILE_COUNT; i++) {
        if(i == CLOCK_FORMAT) {
            if(c->known) {
                ui_radio_switch(rows.line[i], !c->twelve, 22, 165, 0);
                const char * format = c->edit == CLOCK_FORMAT && !c->job
                                          ? (c->draft_hour_24 ? "重试 24 小时" : "重试 12 小时")
                                      : !c->base.writable ? "只读"
                                      : c->twelve         ? "AM / PM"
                                                          : "";
                ui_text_at(rows.line[i], format, base_font_14, MUTED, LV_ALIGN_RIGHT_MID, -73, 0);
            } else {
                ui_text_at(rows.line[i],
                           c->job      ? "正在读取…"
                           : c->notice ? c->notice
                                       : "只读",
                           base_font_14, CONNECTED, LV_ALIGN_RIGHT_MID, -39, 0);
                ui_text_at(rows.line[i], LV_SYMBOL_REFRESH, &lv_font_montserrat_12, MUTED, LV_ALIGN_RIGHT_MID, -14, 0);
            }
            if(!clock_writable(m) && c->known) lv_obj_set_style_opa(rows.line[i], LV_OPA_50, 0);
            continue;
        }
        char scratch[16];
        ui_text_at(rows.line[i], settings_value(m, i, scratch), base_font_16, MUTED, LV_ALIGN_RIGHT_MID, -38, 0);
        ui_text_at(rows.line[i], LV_SYMBOL_RIGHT, &lv_font_montserrat_12, i == m->tile ? WHITE : MUTED,
                   LV_ALIGN_RIGHT_MID, -14, 0);
    }
    lv_label_set_text(setting_ui.hint_enter, m->tile == CLOCK_FORMAT ? (!clock_writable(m) ? "刷新"
                                                                        : c->edit          ? "重试"
                                                                                           : "切换")
                                             : m->tile == CLOCK_ZONE ? "选择"
                                                                     : "详情");
    if(c->edit) lv_label_set_text(setting_ui.hint_back, "取消");
    if(c->operation == CLOCK_WRITING || c->operation == CLOCK_VERIFYING) ui_footer(false, true);
    update_clock();
}
