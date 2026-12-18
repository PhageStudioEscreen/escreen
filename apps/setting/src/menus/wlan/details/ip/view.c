#include "menus/wlan/view.h"

#include "field.h"

static void ip_field_event(lv_event_t * event)
{
    LV_UNUSED(event);
    wifi_ip_feedback(false);
}

void wifi_show_ip_settings(void)
{
    const settings_wifi_t * w  = &setting_ui.model.wifi;
    const wifi_ip_editor_t * e = &w->editor;
    bool dirty                 = wifi_ip_dirty(w);
    ui_radio_heading("WLAN  /  IP 设置", w->state.networks[w->state.connected].ssid, dirty ? "未保存" : "IPv4",
                     dirty ? CONNECTED : MUTED);
    lv_label_set_text(setting_ui.hint_back, e->editing ? "取消" : "返回");
    lv_label_set_text(setting_ui.hint_enter, e->editing            ? "确认"
                                             : e->focus == IP_MODE ? "切换"
                                             : e->focus == IP_SAVE ? "保存"
                                                                   : "编辑");
    wifi_ip_mode_show(e);
    const ui_ipv4_grid_t grid = {
        .focus = e->focus, .editing = e->editing, .manual = e->draft.manual, .changed = ip_field_event};
    for(int i = 0; i < IP_FIELDS; i++) {
        const char * value = settings_wifi_ip(&w->state.networks[w->state.connected], &e->draft, i);
        ui_ipv4_field(&grid, i, wifi_ip_fields[i]->label, value);
    }
    wifi_ip_save_show(e);
    if(e->confirm) ui_ip_confirm_discard(e->confirm);
}
