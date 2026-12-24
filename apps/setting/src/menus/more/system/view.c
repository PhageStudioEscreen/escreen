#include "view.h"
#include "ui/radio.h"

static const struct
{
    const char * title;
    const char * note;
    const char * confirm;
    const char * success;
    const char * failure;
} actions[SYSTEM_ROWS] = {
    [SYSTEM_RESET]   = {"重置设置？", "重置显示、声音和电池偏好，保留连接、应用和存档。", "确认重置", "已恢复默认设置",
                        "重置失败，请检查配置"},
    [SYSTEM_RESTART] = {"重新启动设备？", "设备将立即重启，未保存的更改可能丢失。", "确认重启", "已发送重启请求",
                        "重启失败，请重试"},
    [SYSTEM_LOADER] = {"进入升级模式？", "设备将重启至 Loader 模式，请用 USB 连接电脑。", "确认进入",
                       "已请求进入升级模式", "进入升级模式失败，请重试"},
};

static void confirm_dialog(const settings_model_t * m)
{
    lv_obj_t * shade = ui_box(setting_ui.body, 0, 0, 536, BODY_H, 0, 0x000000);
    lv_obj_set_style_bg_opa(shade, LV_OPA_70, 0);
    lv_obj_add_flag(shade, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_t * panel = ui_box(shade, 69, 13, 398, 145, 14, 0x202128);
    ui_center(panel, actions[m->tile].title, base_font_18, WHITE, 0, -43);
    const char * note = m->tile == SYSTEM_RESET && !m->backend->stage ? "恢复默认设置，保留已安装的应用和用户文件。"
                                                                      : actions[m->tile].note;
    ui_center(panel, note, base_font_14, MUTED, 0, -11);
    for(int i = 0; i < 2; i++) {
        int id            = i ? SYSTEM_PROCEED : SYSTEM_CANCEL;
        lv_obj_t * button = ui_box(panel, 15 + i * 188, 91, 180, 39, 10, PANEL);
        if(m->system.confirm == id) ui_radio_focus(button, 10);
        ui_center(button, i ? actions[m->tile].confirm : "取消", base_font_16, i ? 0xff928f : WHITE, 0, 0);
        ui_clickable(button, ui_click_item, id);
    }
    lv_label_set_text(setting_ui.hint_enter, "确认");
    lv_label_set_text(setting_ui.hint_back, "取消");
}

void system_management_show(const settings_model_t * m)
{
    lv_label_set_text(setting_ui.hint_enter, "操作");
    lv_obj_t * status = setting_ui.status;
    switch(m->system.result) {
        case SYSTEM_IDLE:
#if defined(PC_SIM) && PC_SIM
            lv_label_set_text(status, "重启与升级仅模拟");
#endif
            break;
        case SYSTEM_PENDING:
            lv_label_set_text(status, m->tile == SYSTEM_RESET ? "正在重置设置…" : "正在发送重启请求…");
            ui_footer(false, true);
            break;
        case SYSTEM_DONE:
            if(system_reboot_sent(&m->system, m->tile)) ui_footer(false, true);
            lv_label_set_text(status, actions[m->tile].success);
            lv_obj_set_style_text_color(status, lv_color_hex(0x7addb6), 0);
            break;
        case SYSTEM_PREVIEW:
            lv_label_set_text(status, m->tile == SYSTEM_LOADER ? "已模拟进入升级模式" : "已模拟重新启动");
            lv_obj_set_style_text_color(status, lv_color_hex(CONNECTED), 0);
            break;
        case SYSTEM_FAILED:
            lv_label_set_text(status, actions[m->tile].failure);
            lv_obj_set_style_text_color(status, lv_color_hex(0xff928f), 0);
            break;
    }
    if(m->data.preferences.notice && (m->data.preferences.busy || m->tile == SYSTEM_RESET) &&
       (m->system.result == SYSTEM_IDLE || m->system.result == SYSTEM_FAILED))
        lv_label_set_text(status, m->data.preferences.notice);
    if(m->system.confirm) confirm_dialog(m);
}
