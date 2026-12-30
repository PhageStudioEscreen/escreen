#include "menus/bluetooth/view.h"

#include <stdio.h>

bool bt_progress_key(settings_key_t key)
{
    const bt_flow_t * f = &setting_ui.model.bt.state.flow;
    if(!f->count || f->failed || key == NAV_BACK || f->prompt != BT_NO_PROMPT) return false;
    /* Confirm the passkey without rebuilding the animated panel. */
    if(f->waiting && key == NAV_ENTER) settings_input(&setting_ui.model, key);
    return true;
}

static const char * result(bt_operation_t op)
{
    switch(op) {
        case BT_PAIR: return "已配对并连接";
        case BT_CONNECT: return "已连接";
        case BT_FORGET: return "已忽略设备";
        case BT_DISABLE: return "蓝牙已关闭";
        default: return "已断开连接";
    }
}

bool bt_progress_update(void)
{
    static const char * const messages[] = {"正在连接设备", "正在验证设备", "正在配对",
                                            "正在发现服务", "正在断开连接", "正在移除配对"};
    const bt_snapshot_t * s              = &setting_ui.model.bt.state;
    const bt_flow_t * f                  = &s->flow;
    if(!f->count || f->failed || f->prompt != BT_NO_PROMPT) return false;
    const char *message, *note = NULL;
    char code[48], prompt[96];
    ui_footer(false, !f->waiting);
    if(f->waiting) lv_obj_add_flag(setting_ui.nav_keys, LV_OBJ_FLAG_HIDDEN);
    if(f->step == f->count)
        message = result(f->op);
    else if(f->waiting) {
        bool keyboard = s->devices[f->id].pairing == BT_PASSKEY;
        /* Passkey entry is on the remote keyboard. Only the preview can
         * impersonate that confirmation locally. */
        if(keyboard && !s->simulated) lv_obj_add_flag(setting_ui.enter_keys, LV_OBJ_FLAG_HIDDEN);
        snprintf(code, sizeof(code), "配对码   %03u  %03u", f->code / 1000, f->code % 1000);
        message          = code;
        unsigned seconds = f->duration_ms > f->elapsed_ms ? (f->duration_ms - f->elapsed_ms + 999) / 1000 : 0;
        snprintf(prompt, sizeof(prompt), "%s  ·  %u s",
                 keyboard ? "在蓝牙键盘输入配对码并按回车" : "请核对两台设备显示的配对码", seconds);
        note = prompt;
        lv_label_set_text(setting_ui.hint_enter, keyboard && s->simulated ? "模拟确认" : "确认配对");
    } else
        message = messages[f->steps[f->step]];
    if(f->committed) note = "已提交，正在核对配对状态";
    bool updated = ui_steps_update(f->step, f->elapsed_ms, f->waiting ? 0 : f->duration_ms, message, note);
    lv_obj_update_flag(lv_obj_get_parent(setting_ui.hint_back), LV_OBJ_FLAG_HIDDEN, f->committed);
    return updated;
}

void bt_decision(const char * yes, int choice)
{
    bool accept = setting_ui.model.bt.accept;
    lv_label_set_text(setting_ui.hint_enter, accept ? "确认" : "取消");
    lv_label_set_text(setting_ui.hint_back, "取消");
    for(int i = 0; i < 2; i++) {
        lv_obj_t * button = ui_box(setting_ui.body, 122 + 204 * i, 134, 198, 37, 9, PANEL);
        if(i == (int)accept) ui_radio_focus(button, 9);
        ui_clickable(button, i ? ui_click_item : ui_click_key, i ? choice : NAV_BACK);
        ui_center(button, i ? yes : "取消", base_font_16, WHITE, 0, 0);
    }
}

static void challenge(const bt_flow_t * f)
{
    bool display = f->prompt == BT_DISPLAY_CODE;
    ui_footer(false, display);
    lv_label_set_text(setting_ui.hint_back, "取消");
    lv_obj_t * card    = ui_box(setting_ui.body, 122, 0, 402, 126, 11, PANEL);
    const char * title = display                      ? "请在外设上输入配对码并按回车"
                         : f->prompt == BT_MATCH_CODE ? "两台设备的号码是否一致？"
                         : f->prompt == BT_SERVICE    ? "仅允许本次使用以下服务？"
                                                      : "允许与此设备配对？";
    ui_center(card, title, base_font_16, WHITE, 0, -35);
    ui_center(card,
              f->prompt == BT_SERVICE     ? f->service
              : f->prompt == BT_AUTHORIZE ? "配对授权"
                                          : f->pin,
              base_font_20, CONNECTED, 0, 0);
    char hint[80];
    unsigned seconds = (f->duration_ms - LV_MIN(f->elapsed_ms, f->duration_ms) + 999) / 1000;
    if(display && f->entered)
        snprintf(hint, sizeof(hint), "已输入 %u 位  ·  %u 秒", f->entered, seconds);
    else
        snprintf(hint, sizeof(hint), "剩余 %u 秒", seconds);
    ui_center(card, hint, base_font_14, MUTED, 0, 36);
    if(!display) {
        bt_decision(f->prompt == BT_MATCH_CODE ? "号码一致" : "仅本次允许", (int)f->challenge);
        return;
    }
    lv_obj_t * button = ui_box(setting_ui.body, 122, 134, 402, 37, 9, PANEL);
    ui_clickable(button, ui_click_key, NAV_BACK);
    ui_center(button, "取消配对", base_font_16, WHITE, 0, 0);
}

void bt_progress_show(void)
{
    static const char * const steps[] = {"连接", "验证", "配对", "服务发现", "断开", "移除配对"};
    const bt_snapshot_t * s           = &setting_ui.model.bt.state;
    const bt_flow_t * f               = &s->flow;
    const bt_device_t * d             = f->op == BT_DISABLE ? NULL : &s->devices[f->id];
    const char * heading              = f->op == BT_PAIR      ? "蓝牙  /  配对设备"
                                        : f->op == BT_CONNECT ? "蓝牙  /  连接设备"
                                        : f->op == BT_FORGET  ? "蓝牙  /  忽略设备"
                                        : f->op == BT_DISABLE ? "设置  /  蓝牙"
                                                              : "蓝牙  /  断开连接";
    ui_radio_heading_icon(heading, d ? bt_device_name(d) : s->name, d ? bt_type_name(d->type) : "本机", MUTED,
                          d ? bt_device_icon(d->type) : NULL);
    if(f->waiting && f->prompt != BT_NO_PROMPT) {
        challenge(f);
        return;
    }
    if(f->failed) {
        ui_footer(false, false);
        lv_obj_add_flag(setting_ui.nav_keys, LV_OBJ_FLAG_HIDDEN);
        lv_label_set_text(setting_ui.hint_enter, "重试");
        lv_obj_t * panel = ui_box(setting_ui.body, 122, 0, 402, 126, 11, PANEL);
        ui_center(panel, "配对超时", base_font_20, WHITE, 0, -16);
        ui_center(panel, "请确认设备仍处于配对模式", base_font_14, MUTED, 0, 15);
        lv_obj_t * retry = ui_box(setting_ui.body, 122, 134, 402, 37, 9, PANEL);
        ui_radio_focus(retry, 9);
        ui_clickable(retry, ui_click_key, NAV_ENTER);
        ui_center(retry, "重新配对", base_font_16, WHITE, 0, 0);
        return;
    }
    const char * labels[BT_MAX_STEPS];
    for(unsigned i = 0; i < f->count; i++) labels[i] = steps[f->steps[i]];
    ui_steps_create(labels, f->count);
    bt_progress_update();
}
