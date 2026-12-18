#include "menus/wlan/view.h"

static bool wifi_view_input(settings_key_t key)
{
    if(key == NAV_BACK) return false;
    settings_wifi_t * w = &setting_ui.model.wifi;
    if(w->editor.editing || w->password) {
        if(key == NAV_ENTER && setting_ui.text_input) {
            const char * text = lv_textarea_get_text(setting_ui.text_input);
            if(w->editor.editing) {
                if(settings_wifi_submit_ip(w, text))
                    setting_ui.dirty = true;
                else
                    wifi_ip_feedback(true);
            } else {
                if(settings_wifi_submit_password(w, text))
                    setting_ui.dirty = true;
                else
                    wifi_password_feedback(true);
            }
        }
        return true;
    }
    return w->state.flow.count != 0;
}

static bool wifi_text_key(uint32_t key)
{
    const settings_wifi_t * w = &setting_ui.model.wifi;
    return (w->editor.editing || w->password) && ui_radio_text_key(key, w->editor.editing);
}

static void show(void)
{
    const settings_wifi_t * w = &setting_ui.model.wifi;
    ui_footer(w->password || w->editor.editing, w->state.flow.count != 0);
    if(w->password)
        wifi_show_password();
    else if(w->state.flow.count)
        wifi_progress_show();
    else if(w->editor.open)
        wifi_show_ip_settings();
    else if(w->details)
        wifi_show_network_details();
    else
        wifi_show_networks();
}

const settings_view_t wlan_view = {
    .create   = wifi_scan_create,
    .reset    = wifi_scan_reset,
    .input    = wifi_view_input,
    .text_key = wifi_text_key,
    .refresh  = wifi_progress_update,
    .show     = show,
};
