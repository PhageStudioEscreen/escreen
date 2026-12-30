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
    const wifi_flow_t * flow  = &w->state.flow;
    /* Only the original connection and disconnection flows use the step
     * view. An asynchronous toggle or IP save stays on its existing page. */
    const char * pending = NULL;
    if(flow->op == WIFI_SET_PARAM)
        pending = "正在应用…";
    else if(flow->op == WIFI_SET_AUTO || flow->op == WIFI_SET_IP)
        pending = "正在保存…";
    else if(flow->op == WIFI_TEST)
        pending = "正在测试";
    else if(flow->op == WIFI_ENABLING)
        pending = "正在开启 WLAN";
    else if(flow->op == WIFI_DISABLING && flow->id < 0)
        pending = "正在关闭 WLAN";
    else if(flow->op == WIFI_FORGETTING && flow->id != w->state.connected)
        pending = "正在忽略网络";
    ui_footer(w->password || w->editor.editing, flow->count && !pending);
    if(w->password)
        wifi_show_password();
    else if(flow->count && !pending)
        wifi_progress_show();
    else if(w->local.open)
        wifi_local_show();
    else if(w->editor.open)
        wifi_show_ip_settings();
    else if(w->details)
        wifi_show_network_details();
    else
        wifi_show_networks();
    if(pending)
        ui_network_status(pending, MUTED);
    else if(w->state.failure)
        ui_network_status(w->state.failure, 0xff928f);
}

const settings_view_t wlan_view = {
    .create   = wifi_scan_create,
    .reset    = wifi_scan_reset,
    .input    = wifi_view_input,
    .text_key = wifi_text_key,
    .refresh  = wifi_progress_update,
    .show     = show,
};
