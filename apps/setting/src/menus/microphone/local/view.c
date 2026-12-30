#include "menus/audio/view.h"
#include "ui/controls.h"

#include <stdio.h>
#include <string.h>

static audio_pcm_t drag_target;
static lv_obj_t * level;

static void drag(lv_event_t * event)
{
    settings_model_t * m = &setting_ui.model;
    if(setting_ui.dirty || m->data.input_command.op) return;
    lv_event_code_t code = lv_event_get_code(event);
    if(code == LV_EVENT_PRESSED) {
        drag_target              = m->microphone.pcm;
        m->microphone.mute_focus = false;
    } else if(code == LV_EVENT_PRESS_LOST)
        setting_ui.dirty = true;
    else if(code == LV_EVENT_VALUE_CHANGED || code == LV_EVENT_RELEASED) {
        unsigned percent = lv_slider_get_value(lv_event_get_target(event)) * 5;
        if(code == LV_EVENT_RELEASED) {
            if(mic_same_input(&drag_target, &m->microphone.pcm)) mic_adjust(m, INPUT_SET_GAIN, percent);
            setting_ui.dirty = true;
        } else
            lv_label_set_text_fmt(level, "%u%%", percent);
    }
}

void mic_local_show(void)
{
    const settings_model_t * m = &setting_ui.model;
    const settings_audio_t * s = &m->microphone;
    const audio_pcm_t * pcm    = &s->pcm;
    bool busy                  = m->data.input_command.op != INPUT_NO_WRITE;
    bool gain                  = pcm->input.gain && !pcm->input.automatic;
    lv_label_set_text(setting_ui.title, "麦克风  /  设备设置");
    lv_obj_t * info = ui_box(setting_ui.body, 122, 0, 402, 39, 10, PANEL);
    lv_obj_t * id   = ui_text_at(info, pcm->card, base_font_14, MUTED, LV_ALIGN_LEFT_MID, 14, 0);
    lv_obj_set_style_max_width(id, 245, 0);
    lv_label_set_long_mode(id, LV_LABEL_LONG_SCROLL_CIRCULAR);
    char node[32];
    snprintf(node, sizeof(node), "pcmC%uD%uc", pcm->index, pcm->device);
    ui_text_at(info, node, base_font_14, MUTED, LV_ALIGN_RIGHT_MID, -14, 0);
    lv_obj_t * row = ui_box(setting_ui.body, 122, 46, 402, 43, 10, PANEL);
    if(!s->mute_focus && gain) ui_radio_focus(row, 10);
    ui_text_at(row, "输入增益", base_font_16, gain ? WHITE : MUTED, LV_ALIGN_LEFT_MID, 14, 0);
    if(gain) {
        ui_box(row, UI_TRACK_X, 18, UI_TRACK_WIDTH, 6, 3, 0x3c3d49);
        lv_obj_t * slider = ui_level_slider(row, MIC_GAIN, busy ? NULL : drag);
        lv_slider_set_value(slider, (pcm->input.percent + 2) / 5, LV_ANIM_OFF);
        level = ui_text_at(row, "", base_font_16, WHITE, LV_ALIGN_RIGHT_MID, -14, 0);
        lv_label_set_text_fmt(level, "%u%%", pcm->input.percent);
    } else
        ui_text_at(row, pcm->input.automatic ? "自动增益已开启" : "设备不支持", base_font_14, MUTED, LV_ALIGN_RIGHT_MID,
                   -14, 0);
    row = ui_box(setting_ui.body, 122, 94, 402, 43, 10, PANEL);
    if(s->mute_focus && pcm->input.gate) ui_radio_focus(row, 10);
    ui_text_at(row, "输入静音", base_font_16, pcm->input.gate ? WHITE : MUTED, LV_ALIGN_LEFT_MID, 14, 0);
    if(pcm->input.gate) {
        ui_radio_switch(row, pcm->input.muted, 22, 165, 0);
        if(!busy) ui_clickable(row, ui_click_item, MIC_INPUT_SWITCH);
    } else
        ui_text_at(row, "无独立开关", base_font_14, MUTED, LV_ALIGN_RIGHT_MID, -14, 0);
    const char * hint = busy                   ? "正在核对设备…"
                        : m->data.input_failed ? "未确认更改，按 R 重新读取"
                                               : "仅调整此输入设备，不启动录音";
    ui_text_at(setting_ui.body, hint, base_font_14, m->data.input_failed ? 0xff928f : MUTED, LV_ALIGN_TOP_LEFT, 136,
               146);
    if(busy || (!gain && !pcm->input.gate))
        ui_footer(false, true);
    else if(!s->mute_focus)
        ui_adjust_footer(pcm->input.gate);
    else
        lv_label_set_text(setting_ui.hint_enter, pcm->input.muted ? "解除静音" : "静音");
}

void mic_filtered_show(int count)
{
    const settings_model_t * m = &setting_ui.model;
    lv_obj_add_flag(setting_ui.nav_keys, LV_OBJ_FLAG_HIDDEN);
    if(!m->microphone.diagnostics) {
        lv_obj_t * panel = ui_box(setting_ui.body, 122, 0, 402, 119, 12, PANEL);
        ui_center(panel, "暂无可用麦克风", base_font_18, WHITE, 0, -14);
        ui_center(panel, "已检测到的输入均不适用于本机", base_font_14, MUTED, 0, 16);
        lv_obj_t * button = ui_box(setting_ui.body, 122, 127, 402, 44, 10, PANEL);
        ui_radio_focus(button, 10);
        ui_clickable(button, ui_click_item, MIC_INPUT_INFO);
        ui_center(button, "查看检测结果", base_font_16, WHITE, 0, 0);
        lv_label_set_text(setting_ui.hint_enter, "查看");
        return;
    }
    lv_label_set_text(setting_ui.title, "麦克风  /  检测结果");
    lv_label_set_text_fmt(setting_ui.status, "已排除 %d 个输入", count);
    lv_label_set_text(setting_ui.hint_enter, "返回");
    lv_obj_t * panel = ui_box(setting_ui.body, 122, 0, 402, 123, 11, PANEL);
    ui_clickable(panel, ui_click_key, NAV_BACK);
    int row = 0;
    for(int i = 0; i < m->data.audio.count && row < 3; i++) {
        const audio_pcm_t * p = &m->data.audio.items[i];
        if(!p->capture || mic_card_allowed(&m->mic_filter, p->card, p->device)) continue;
        int height = 123 / LV_MIN(count, 3);
        int y      = height * row++;
        if(y) ui_box(panel, 13, y, 376, 1, 0, 0x303136);
        lv_obj_t * line = ui_box(panel, 0, y, 402, height, 0, NO_FILL);
        lv_obj_t * name =
            ui_text_at(line, audio_card_name(p), base_font_16, WHITE, LV_ALIGN_LEFT_MID, 14, count <= 2 ? -10 : 0);
        lv_obj_set_size(name, 210, lv_font_get_line_height(base_font_16));
        lv_obj_update_layout(name);
        lv_label_set_long_mode(name, LV_LABEL_LONG_DOT);
        if(count <= 2) {
            char node[32];
            snprintf(node, sizeof(node), "pcmC%uD%uc", p->index, p->device);
            ui_text_at(line, node, base_font_14, MUTED, LV_ALIGN_LEFT_MID, 14, 12);
        }
        const char * why = !strcmp(p->card, "rockchipes8311")    ? "扬声器回环"
                           : !strcmp(p->card, "rk3506acodecmic") ? "此机型不支持"
                                                                 : "硬件规则已排除";
        ui_text_at(line, why, base_font_14, MUTED, LV_ALIGN_RIGHT_MID, -14, 0);
    }
    ui_text_at(setting_ui.body, count > 3 ? "仅显示前 3 个  ·  按 R 刷新" : "仅检测设备，未开启录音  ·  按 R 刷新",
               base_font_14, MUTED, LV_ALIGN_TOP_LEFT, 136, 137);
}
