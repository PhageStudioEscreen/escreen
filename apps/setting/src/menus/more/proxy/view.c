#include "menus/more/proxy/view.h"
#include "core/network_form.h"
#include <stdio.h>

enum { BAD = 0xff928f, GOOD = 0x7addb6 };

static void status(const char * text, uint32_t color)
{
    lv_label_set_text(setting_ui.status, text);
    lv_obj_set_style_text_color(setting_ui.status, lv_color_hex(color), 0);
}

static lv_obj_t * row(int i, int height, bool selected, bool enabled, int id)
{
    lv_obj_t * line = ui_box(setting_ui.body, 122, i * (height + 3), 402, height, 9, PANEL);
    if(selected) ui_radio_focus(line, 9);
    if(enabled) ui_clickable(line, ui_click_item, id);
    return line;
}

static void action(const settings_proxy_t * p, int id, int x, int width, const char * label)
{
    bool enabled = proxy_selectable(p, id);
    lv_obj_t * button =
        ui_box(setting_ui.body, x, 135, width, 36, 10, id == PROXY_SAVE && enabled ? 0x38496e : 0x242630);
    if(p->focus == id && (enabled || p->operation != PROXY_IDLE)) ui_radio_focus(button, 10);
    if(enabled) ui_clickable(button, ui_click_item, id);
    ui_center(button, label, base_font_16, enabled ? WHITE : MUTED, 0, 0);
    if(!enabled && p->operation == PROXY_IDLE) lv_obj_set_style_opa(button, LV_OPA_50, 0);
}

static void result(const settings_proxy_t * p)
{
    uint32_t color = MUTED;
    char timing[48];
    const char * text = "尚未检测";
    if(p->operation == PROXY_TESTING) {
        color = BLUE;
        text  = "正在检测…";
    } else if(p->result == PROXY_SUCCESS) {
        color = GOOD;
        snprintf(timing, sizeof(timing), "统一延迟  %u ms", p->elapsed_ms);
        text = timing;
    } else if(p->result == PROXY_FAILURE) {
        color = BAD;
        text  = p->failure;
    }
    ui_box(setting_ui.body, 126, 149, 8, 8, 4, color);
    ui_text_at(setting_ui.body, text, base_font_14, color, LV_ALIGN_TOP_LEFT, 141, 144);
}

static void picker(const settings_proxy_t * p)
{
    static const char * const help[] = {"通过 HTTP 代理访问", "由代理解析目标域名", "混合端口，使用 HTTP"};
    lv_label_set_text(setting_ui.title, "更多设置  /  代理类型");
    lv_label_set_text(setting_ui.hint_enter, "确定");
    lv_label_set_text(setting_ui.hint_back, "取消");
    for(int i = 0; i < 3; i++) {
        lv_obj_t * line = row(i, 54, i == p->choice, true, PROXY_CHOICE + i);
        ui_text_at(line, proxy_type_name(i), base_font_16, WHITE, LV_ALIGN_LEFT_MID, 15, 0);
        ui_text_at(line, help[i], base_font_14, MUTED, LV_ALIGN_RIGHT_MID, -45, 0);
        if(i == (int)p->draft.type)
            ui_text_at(line, LV_SYMBOL_OK, &lv_font_montserrat_16, CONNECTED, LV_ALIGN_RIGHT_MID, -15, 0);
    }
}

static void form(const settings_proxy_t * p)
{
    bool on       = p->draft.enabled;
    char port[12] = "未填写";
    if(p->draft.port) snprintf(port, sizeof(port), "%u", p->draft.port);
    const char * values[] = {NULL, proxy_type_name(p->draft.type), *p->draft.host ? p->draft.host : "未填写", port};
    for(int i = 0; i < (on ? 4 : 1); i++) {
        bool enabled    = proxy_selectable(p, i);
        lv_obj_t * line = row(i, on ? 30 : 43, i == p->focus && enabled, enabled, i);
        ui_text_at(line, settings_item(&setting_ui.model, i).label, base_font_16, WHITE, LV_ALIGN_LEFT_MID, 14, 0);
        if(i == PROXY_SWITCH)
            ui_radio_switch(line, on, 20, 165, 0);
        else {
            lv_obj_t * label = ui_text_at(line, values[i], base_font_16, MUTED, LV_ALIGN_RIGHT_MID, -36, 0);
            lv_obj_set_style_max_width(label, 260, 0);
            lv_label_set_long_mode(label, LV_LABEL_LONG_SCROLL_CIRCULAR);
            if(enabled) ui_text_at(line, LV_SYMBOL_RIGHT, &lv_font_montserrat_12, MUTED, LV_ALIGN_RIGHT_MID, -14, 0);
        }
    }
    if(on) {
        result(p);
        action(p, PROXY_TEST, 334, 99, "测试连接");
    } else {
        lv_obj_t * box = ui_box(setting_ui.body, 122, 50, 402, 78, 11, PANEL);
        ui_center(box, "不使用代理，应用将直接连接网络", base_font_16, WHITE, 0, -12);
        const char * note = !p->base.config.enabled && proxy_dirty(p) ? "重新开启后可继续编辑并保存"
                            : *p->base.config.host                    ? "已保存的服务器信息会保留"
                                                                      : "开启后可配置已有代理服务器";
        ui_center(box, note, base_font_14, MUTED, 0, 14);
    }
    action(p, PROXY_SAVE, 440, 84, "保存");
    if(p->operation == PROXY_SAVING) {
        status("正在保存…", BLUE);
        ui_footer(false, true);
    } else if(p->notice)
        status(p->notice, p->saved ? GOOD : BAD);
    else if(!p->base.writable)
        status("当前配置只读", MUTED);
    else if(proxy_dirty(p))
        status("有未保存的更改", CONNECTED);
    else
        status(on ? "已开启" : "已关闭", MUTED);
    if(!p->base.writable) {
        lv_obj_add_flag(setting_ui.nav_keys, LV_OBJ_FLAG_HIDDEN);
        if(!on) ui_footer(false, true);
    }
    if(p->operation == PROXY_TESTING && p->focus == PROXY_TEST)
        lv_obj_add_flag(setting_ui.enter_keys, LV_OBJ_FLAG_HIDDEN);
    lv_label_set_text(setting_ui.hint_enter, p->focus == PROXY_SWITCH ? "切换"
                                             : p->focus == PROXY_TYPE ? "选择"
                                             : p->focus == PROXY_SAVE ? "保存"
                                             : p->focus == PROXY_TEST ? "检测"
                                                                      : "编辑");
}

static void show(void)
{
    const settings_model_t * m = &setting_ui.model;
    const settings_proxy_t * p = &m->proxy;
    if(p->panel == PROXY_INPUT) {
        proxy_input_show();
        return;
    }
    ui_radio_heading("更多设置  /  网络代理", "", m->backend->stage ? "网络代理" : "模拟数据", MUTED);
    lv_obj_set_style_text_font(setting_ui.status, base_font_14, 0);
    if(!p->known) {
        bool loading = p->operation == PROXY_READING;
        ui_footer(false, loading);
        lv_obj_add_flag(setting_ui.nav_keys, LV_OBJ_FLAG_HIDDEN);
        const char * msg = p->recovery == PROXY_UNCERTAIN  ? "正在确认保存结果…"
                           : p->recovery == PROXY_CONFLICT ? "配置已变化，正在重新读取…"
                                                           : "正在读取代理配置…";
        lv_obj_t * box   = ui_box(setting_ui.body, 122, 0, 402, BODY_H, 12, PANEL);
        ui_center(box, loading ? msg : proxy_summary(p), base_font_18, loading ? WHITE : BAD, 0, -20);
        if(loading)
            lv_obj_align(ui_radio_spinner_create(box, 22), LV_ALIGN_CENTER, 0, 22);
        else {
            lv_obj_t * retry = ui_box(box, 126, 96, 150, 40, 10, NO_FILL);
            ui_radio_focus(retry, 10);
            ui_clickable(retry, ui_click_item, PROXY_RELOAD);
            ui_center(retry, "重新读取", base_font_16, WHITE, 0, 0);
            lv_label_set_text(setting_ui.hint_enter, "重试");
        }
    } else if(p->panel == PROXY_PICKER)
        picker(p);
    else
        form(p);
    if(p->confirm) {
        ui_footer(false, false);
        ui_ip_confirm_discard(p->confirm);
    }
}

static bool refresh(void)
{
    return setting_ui.model.proxy.panel == PROXY_INPUT;
}

const settings_view_t proxy_view = {
    .show = show, .input = proxy_input_action, .text_key = proxy_input_key, .refresh = refresh};
