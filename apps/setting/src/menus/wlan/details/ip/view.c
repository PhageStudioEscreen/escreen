#include "menus/wlan/view.h"

#include "field.h"

static void ip_field_event(lv_event_t * event)
{
    if(lv_event_get_code(event) == LV_EVENT_PRESSED)
        setting_ui.replace_text = false;
    else
        wifi_ip_feedback(false);
}

void wifi_show_ip_settings(void)
{
    const settings_wifi_t * w  = &setting_ui.model.wifi;
    const wifi_ip_editor_t * e = &w->editor;
    bool manual                = e->draft.manual;
    ui_radio_heading("WLAN  /  IP 设置", w->state.networks[w->state.connected].ssid, "IPv4", MUTED);
    lv_label_set_text(setting_ui.hint_back, "取消");
    lv_label_set_text(setting_ui.hint_enter, e->editing            ? "确认"
                                             : e->focus == IP_MODE ? "切换"
                                             : e->focus == IP_SAVE ? "保存"
                                                                   : "编辑");
    wifi_ip_mode_show(e);
    for(int i = 0; i < IP_FIELDS; i++) {
        lv_obj_t * cell = ui_box(setting_ui.body, 122 + (i % 2) * 204, 38 + (i / 2) * 48, 198, 43, 9, PANEL);
        if(e->focus == i) ui_radio_focus(cell, 9);
        if(manual && !e->editing) ui_clickable(cell, ui_click_item, i);
        ui_text_at(cell, wifi_ip_fields[i]->label, base_font_14, MUTED, LV_ALIGN_LEFT_MID, 12, -10);
        const char * value = settings_wifi_ip(&w->state.networks[w->state.connected], &e->draft, i);
        if(e->editing && e->focus == i) {
            setting_ui.text_input = ui_radio_single_line_input(cell, 178, 22, base_font_16);
            lv_obj_align(setting_ui.text_input, LV_ALIGN_LEFT_MID, 9, 10);
            /* Keep one extra character so an overlong entry is rejected,
             * not silently truncated into a different valid address. */
            lv_textarea_set_max_length(setting_ui.text_input, sizeof(e->draft.value[i]));
            lv_textarea_set_text(setting_ui.text_input, value);
            setting_ui.replace_text = true;
            lv_obj_add_event_cb(setting_ui.text_input, ip_field_event, LV_EVENT_PRESSED, NULL);
            lv_obj_add_event_cb(setting_ui.text_input, ip_field_event, LV_EVENT_VALUE_CHANGED, NULL);
        } else
            ui_text_at(cell, value, base_font_16, manual ? WHITE : 0xc4c6d0, LV_ALIGN_LEFT_MID, 12, 10);
    }
    wifi_ip_save_show(e);
}
