#include "menus/wlan/controller.h"
#include "menus/wlan/view.h"

#include <math.h>
#include <stdio.h>

static const char * label(wifi_param_t param, int value)
{
    static const char * const rate[] = {
        [WIFI_RATE_AUTO] = "自动", [WIFI_RATE_24] = "24 Mbps", [WIFI_RATE_36] = "36 Mbps", [WIFI_RATE_54] = "54 Mbps"};
    static const char * const saving[] = {[WIFI_LPS_OFF] = "关闭", [WIFI_LPS_MIN] = "低", [WIFI_LPS_MAX] = "高"};
    return param == WIFI_TX_RATE ? rate[value] : saving[value];
}

/* Show one live target for all sleep policies. Moving focus is not
 * a power change; the value comes from the published TX rate sample. */
static const char * power_text(const wifi_snapshot_t * state, char text[96])
{
    if(state->connected < 0) return "连接后显示发射功率";
    wifi_tx_power_t power = state->observation.tx_power;
    if(!power.valid) return "目标发射功率暂不可用";
    double dbm   = power.mbm / 100.0;
    double mw    = pow(10.0, dbm / 10.0);
    int decimals = power.mbm % 100 == 0 ? 0 : power.mbm % 10 == 0 ? 1 : 2;
    if(mw < 0.01)
        snprintf(text, 96, "目标发射功率 %.*f dBm（低于 0.01 mW）", decimals, dbm);
    else
        snprintf(text, 96, "目标发射功率 %.*f dBm（约 %.*f mW）", decimals, dbm, mw < 1 ? 2 : mw < 10 ? 1 : 0, mw);
    return text;
}

static void options(const settings_wifi_t * w)
{
    wifi_param_t param = w->local.item;
    bool tx            = param == WIFI_TX_RATE;
    ui_radio_heading(tx ? "WLAN  /  发送速率" : "WLAN  /  无线省电", "", "本机", MUTED);
    char power[96];
    ui_network_status(tx ? "物理速率，非实际网速" : power_text(&w->state, power), MUTED);
    lv_label_set_text(setting_ui.hint_enter, "应用");
    lv_label_set_text(setting_ui.hint_back, "取消");
    int count  = wifi_param_count(param);
    int stride = (BODY_H + 5) / count;
    for(int i = 0; i < count; i++) {
        lv_obj_t * row = ui_box(setting_ui.body, 122, stride * i, 402, stride - 5, 10, PANEL);
        if(w->local.choice == i) ui_radio_focus(row, 10);
        ui_clickable(row, ui_click_item, i);
        ui_text_at(row, label(param, i + 1), base_font_16, WHITE, LV_ALIGN_LEFT_MID, 18, 0);
        if(tx && i + 1 == WIFI_RATE_36) ui_text_at(row, "兼容", base_font_14, MUTED, LV_ALIGN_LEFT_MID, 110, 0);
        if(!tx) {
            static const char * const hint[] = {[WIFI_LPS_OFF] = "保持唤醒",
                                                [WIFI_LPS_MIN] = "兼顾响应与省电",
                                                [WIFI_LPS_MAX] = "优先省电，可能增加延迟"};
            ui_text_at(row, hint[i + 1], base_font_14, MUTED, LV_ALIGN_LEFT_MID, 110, 0);
        }
        if(w->state.observation.param[param] == i + 1)
            ui_text_at(row, LV_SYMBOL_OK, &lv_font_montserrat_14, CONNECTED, LV_ALIGN_RIGHT_MID, -22, 0);
    }
}

void wifi_local_show(void)
{
    const settings_wifi_t * w = &setting_ui.model.wifi;
    if(w->local.picking) {
        options(w);
        return;
    }
    ui_radio_heading("WLAN  /  本机设置", "", "本机", MUTED);
    ui_network_status("重启后恢复默认", MUTED);
    lv_label_set_text(setting_ui.hint_enter, "选择");
    for(int p = 0; p < WIFI_PARAMS; p++) {
        const char * reason = wifi_param_unavailable(w, p);
        lv_obj_t * row      = ui_box(setting_ui.body, 122, 89 * p, 402, 82, 12, PANEL);
        if(w->local.item == p) ui_radio_focus(row, 12);
        if(!reason) ui_clickable(row, ui_click_item, p);
        ui_text_at(row, p == WIFI_TX_RATE ? "发送速率" : "无线省电", base_font_18, reason ? MUTED : WHITE,
                   LV_ALIGN_LEFT_MID, 18, -13);
        const char * value = reason ? reason : label(p, w->state.observation.param[p]);
        char power[96], summary[128];
        if(p == WIFI_LPS && !reason) {
            snprintf(summary, sizeof(summary), "%s  ·  %s", value, power_text(&w->state, power));
            value = summary;
        }
        lv_obj_t * detail = ui_text_at(row, value, base_font_14, MUTED, LV_ALIGN_LEFT_MID, 18, 14);
        lv_obj_set_style_max_width(detail, 330, 0);
        lv_label_set_long_mode(detail, LV_LABEL_LONG_SCROLL_CIRCULAR);
        if(!reason) ui_text_at(row, LV_SYMBOL_RIGHT, &lv_font_montserrat_14, MUTED, LV_ALIGN_RIGHT_MID, -39, 0);
    }
}
