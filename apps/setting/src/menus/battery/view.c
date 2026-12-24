#include "ui/radio.h"

#include <stdio.h>
#include <stdlib.h>

enum { LOW = 0xff928f, CHARGING = 0x7addb6, TRACK = 0x34343e, METER_WIDTH = 370 };

static void status(const settings_model_t * m)
{
    lv_obj_t * label = setting_ui.status;
    if(!m->battery_internal) {
        lv_label_set_text(label, m->data.battery_notice ? m->data.battery_notice
                                 : battery_level(m) < 0 ? "等待键盘上报电量"
                                                        : "电量由键盘估算，仅供参考");
    } else if(m->write_failed || battery_warning_active(m)) {
        lv_obj_set_style_text_color(label, lv_color_hex(LOW), 0);
        lv_label_set_text(label, m->write_failed ? "设置未保存，请重试" : "电量偏低，请及时充电");
    } else {
        const battery_readings_t * b = &m->data.battery;
        char voltage[24] = "", temperature[32] = "";
        if(b->millivolts)
            snprintf(voltage, sizeof(voltage), "电压 %u.%03u V", b->millivolts / 1000, b->millivolts % 1000);
        if(b->temperature_reported) {
            int t = abs(b->deci_celsius);
            snprintf(temperature, sizeof(temperature), "温度 %s%d.%d °C", b->deci_celsius < 0 ? "-" : "", t / 10,
                     t % 10);
        }
        lv_label_set_text_fmt(label, "%s%s%s", voltage, *voltage && *temperature ? "  ·  " : "", temperature);
    }
}

static void charge(lv_obj_t * parent, const settings_model_t * m, int y)
{
    bool active     = settings_number(m, KEY_BATTERY_CHARGING) == CHARGE_ACTIVE;
    uint32_t color  = active ? CHARGING : MUTED;
    lv_obj_t * text = ui_text_at(parent, battery_charge_text(m), base_font_16, color, LV_ALIGN_RIGHT_MID, -16, y);
    if(active) {
        lv_obj_t * bolt = ui_center(parent, LV_SYMBOL_CHARGE, &lv_font_montserrat_16, color, 0, 0);
        lv_obj_align_to(bolt, text, LV_ALIGN_OUT_LEFT_MID, -7, 0);
    }
}

static void meter(lv_obj_t * panel, const settings_model_t * m, bool low)
{
    int level        = battery_level(m);
    bool segmented   = !m->battery_internal;
    int height       = segmented ? 16 : 10;
    lv_obj_t * track = ui_box(panel, 16, segmented ? 63 : 54, METER_WIDTH, height, 5, TRACK);
    lv_obj_set_style_clip_corner(track, true, 0);
    if(level > 0) {
        int width      = (METER_WIDTH * level + 50) / 100;
        lv_obj_t * bar = ui_box(track, 0, 0, width, height, 0, low ? LOW : AZURE);
        if(!low) ui_accent_gradient(bar, LV_GRAD_DIR_HOR);
    }
    if(segmented) {
        for(int i = 1; i < 10; i++) ui_box(track, i * METER_WIDTH / 10 - 2, 0, 4, height, 0, PANEL);
    }
    if(level < 0) lv_obj_set_style_opa(track, LV_OPA_40, 0);
}

static void readings(const settings_model_t * m)
{
    bool internal    = m->battery_internal;
    int level        = battery_level(m);
    bool low         = internal ? battery_warning_active(m) : level >= 0 && level <= 20;
    lv_obj_t * panel = ui_box(setting_ui.body, 122, 0, 402, internal ? 82 : 104, 11, PANEL);
    char text[16];
    ui_text_at(panel, settings_item(m, BATTERY_LEVEL).label, base_font_16, WHITE, LV_ALIGN_LEFT_MID, 16, -16);
    ui_text_at(panel, settings_value(m, BATTERY_LEVEL, text), level < 0 ? base_font_16 : base_font_24,
               level < 0 ? MUTED
               : low     ? LOW
                         : WHITE,
               internal ? LV_ALIGN_LEFT_MID : LV_ALIGN_RIGHT_MID, internal ? 96 : -16, -16);
    meter(panel, m, low);
    if(internal) {
        charge(panel, m, -16);
    } else {
        lv_obj_t * line = ui_box(setting_ui.body, 122, 111, 402, 60, 11, PANEL);
        ui_text_at(line, settings_item(m, BATTERY_CHARGING).label, base_font_16, WHITE, LV_ALIGN_LEFT_MID, 16, 0);
        charge(line, m, 0);
    }
}

static void choose_warning(lv_event_t * event)
{
    if(setting_ui.dirty) return;
    battery_set_warning(&setting_ui.model, (int)(intptr_t)lv_event_get_user_data(event));
    setting_ui.dirty = true;
}

static void preferences(const settings_model_t * m)
{
    lv_obj_t * panel = ui_box(setting_ui.body, 122, 89, 402, 82, 10, PANEL);
    for(int row = BATTERY_WARNING; row <= BATTERY_SAVER; row++) {
        settings_item_t item = settings_item(m, row);
        int value            = settings_number(m, item.key);
        lv_obj_t * line      = ui_box(panel, 0, row == BATTERY_WARNING ? 0 : 41, 402, 41, 10, NO_FILL);
        if(row == m->tile) ui_radio_focus(line, 10);
        ui_text_at(line, item.label, base_font_16, WHITE, LV_ALIGN_LEFT_MID, 14, 0);
        if(!settings_can_edit(m, item.key)) lv_obj_set_style_opa(line, LV_OPA_50, 0);
        if(row == BATTERY_SAVER) {
            ui_radio_switch(line, value, 22, 165, 0);
            if(settings_can_edit(m, item.key)) ui_clickable(line, ui_click_item, row);
        } else {
            for(int i = 0; i <= BATTERY_WARNING_MAX; i++) {
                lv_obj_t * button = ui_box(line, 140 + 63 * i, 5, 59, 31, 7, i == value ? AZURE : 0x292a34);
                if(i == value) ui_accent_gradient(button, LV_GRAD_DIR_HOR);
                ui_center(button, item.options[i], base_font_14, i == value ? 0x101118 : MUTED, 0, 0);
                if(settings_can_edit(m, item.key)) ui_clickable(button, choose_warning, i);
            }
        }
    }
    if(m->tile == BATTERY_WARNING)
        ui_adjust_footer(true);
    else
        lv_label_set_text(setting_ui.hint_enter, "切换");
}

static void show(void)
{
    const settings_model_t * m = &setting_ui.model;
    lv_obj_t * side            = ui_box(setting_ui.body, 12, 0, 102, BODY_H, 0, NO_FILL);
    ui_clickable(side, ui_click_key, NAV_BACK);
    ui_icon(side, m->home, 51, 62, RADIO_ICON);
    ui_center(side, m->battery_internal ? "内置电池" : "共享电池", base_font_16, WHITE, 0, 42);
    status(m);
    readings(m);
    if(m->battery_internal)
        preferences(m);
    else
        ui_footer(false, true);
}

const settings_view_t battery_view = {.show = show};
