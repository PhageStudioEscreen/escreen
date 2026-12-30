#include "menus/audio/view.h"

#include <stdio.h>
#include <string.h>

static void audition(void)
{
    const settings_model_t * m = &setting_ui.model;
    const char * block         = audio_trial_blocked(m);
    audio_trial_t trial        = m->sound.trial;
    bool playing               = trial == TRIAL_PLAYING || trial == TRIAL_REQUESTED;
    bool error                 = trial == TRIAL_FAILED;
    char level[48];
    snprintf(level, sizeof(level), "媒体音量  %u%%", settings_number(m, KEY_SOUND_VOLUME));
    const char * label = block                 ? block
                         : error               ? "播放失败"
                         : playing             ? "正在试听…"
                         : trial == TRIAL_DONE ? "试听结束"
                                               : level;
    ui_text_at(setting_ui.body, label, base_font_14, error ? 0xff928f : MUTED, LV_ALIGN_TOP_LEFT, 136, 140);
    lv_obj_t * button = ui_box(setting_ui.body, 343, 128, 181, 43, 10, PANEL);
    if(!block) {
        ui_radio_focus(button, 10);
        ui_clickable(button, ui_click_key, NAV_ENTER);
        ui_footer(false, false);
        lv_obj_add_flag(setting_ui.nav_keys, LV_OBJ_FLAG_HIDDEN);
        lv_label_set_text(setting_ui.hint_enter, playing ? "停止" : error ? "重试" : "试听");
    }
    ui_center(button, playing ? LV_SYMBOL_STOP : LV_SYMBOL_PLAY, &lv_font_montserrat_16, block ? MUTED : CONNECTED, -42,
              0);
    ui_center(button,
              playing               ? "停止试听"
              : error               ? "重新试听"
              : trial == TRIAL_DONE ? "再次试听"
                                    : "试听声音",
              base_font_16, block ? MUTED : WHITE, 12, 0);
}

static void show_detail(const audio_pcm_t * pcm)
{
    ui_footer(false, true);
    bool test        = !pcm->capture && !pcm->device && !strcmp(pcm->card, "rockchipes8311");
    lv_obj_t * panel = ui_box(setting_ui.body, 122, 0, 402, test ? 120 : BODY_H, 11, PANEL);
    ui_clickable(panel, ui_click_key, NAV_BACK);
    char node[36];
    snprintf(node, sizeof(node), "pcmC%uD%u%c", pcm->index, pcm->device, pcm->capture ? 'c' : 'p');
    const char * labels[] = {"声卡 ID", "PCM 节点", "设备方向"};
    const char * values[] = {pcm->card, node, pcm->capture ? "音频输入" : "音频输出"};
    for(int i = 0; i < 3; i++) {
        int y = i * 40 + 20;
        ui_text_at(panel, labels[i], base_font_14, MUTED, LV_ALIGN_TOP_LEFT, 16, y - 9);
        lv_obj_t * v = ui_text_at(panel, values[i], base_font_16, WHITE, LV_ALIGN_TOP_RIGHT, -16, y - 10);
        lv_obj_set_style_max_width(v, 266, 0);
        lv_label_set_long_mode(v, LV_LABEL_LONG_SCROLL_CIRCULAR);
        if(!test || i != 2) ui_box(panel, 14, y + 19, 374, 1, 0, 0x303136);
    }
    if(test) {
        audition();
        return;
    }
    bool failed       = pcm->capture && setting_ui.model.data.input_failed;
    const char * hint = failed         ? "未确认更改，按 R 重新读取"
                        : pcm->capture ? "仅识别设备，未开启录音"
                                       : "仅识别设备，未切换播放输出";
    ui_center(panel, hint, base_font_14, failed ? 0xff928f : MUTED, 0, 60);
}

void audio_inventory_show(void)
{
    settings_model_t * m           = &setting_ui.model;
    settings_audio_t * s           = audio_state(m);
    bool mic                       = m->page == PAGE_MICROPHONE;
    const audio_inventory_t * list = &m->data.audio;
    const char * title             = mic ? (s->pcm_detail ? "麦克风  /  设备详情" : "设置  /  麦克风")
                                         : (s->pcm_detail ? "声音  /  设备详情" : "声音  /  输出设备");
    ui_radio_heading(title, "", mic ? "音频输入" : "音频输出", MUTED);
    lv_obj_set_style_text_font(setting_ui.status, base_font_14, 0);
    lv_obj_set_style_text_color(setting_ui.status, lv_color_hex(MUTED), 0);
    if(s->pcm_detail) {
        lv_label_set_text(setting_ui.status, audio_card_name(&s->pcm));
        if(mic && (s->pcm.input.gain || s->pcm.input.gate || s->pcm.input.automatic))
            mic_local_show();
        else
            show_detail(&s->pcm);
        return;
    }
    int excluded = mic_filtered_count(m);
    if(mic && !s->count && excluded) {
        mic_filtered_show(excluded);
        return;
    }
    if(!s->count) {
        ui_footer(false, true);
        const char * hint = list->status == AUDIO_PROBING                       ? "请稍候"
                            : list->status == AUDIO_UNREADABLE || list->partial ? "请检查声卡，按 R 重试"
                            : mic && !m->mic_filter.loaded                      ? "等待设置服务提供硬件规则"
                            : mic ? "接入支持的设备后将自动刷新"
                                  : "连接声卡后将自动刷新";
        lv_obj_t * panel  = ui_box(setting_ui.body, 122, 0, 402, BODY_H, 11, PANEL);
        ui_center(panel, audio_inventory_summary(m, mic), base_font_18, WHITE, 0, -14);
        ui_center(panel, hint, base_font_14, MUTED, 0, 16);
        return;
    }
    lv_label_set_text_fmt(setting_ui.status, "已检测 %d 个  ·  %s", s->count,
                          list->partial ? "信息不完整"
                          : mic         ? "音频输入"
                                        : "音频输出");
    lv_label_set_text(setting_ui.hint_enter, "详情");
    int rows = LV_MIN(s->count, AUDIO_VISIBLE_ROWS);
    for(int i = 0; i < rows; i++) {
        int row                 = s->top + i;
        const audio_pcm_t * pcm = &list->items[s->ids[row]];
        bool focused            = s->focus == row;
        lv_obj_t * line         = ui_box(setting_ui.body, 122, i * 43, 402, 40, 10, PANEL);
        if(focused) ui_radio_focus(line, 10);
        ui_clickable(line, ui_click_item, row);
        lv_obj_t * name = ui_text_at(line, audio_card_name(pcm), base_font_16, WHITE, LV_ALIGN_LEFT_MID, 14, 0);
        lv_obj_set_style_max_width(name, 268, 0);
        lv_label_set_long_mode(name, focused ? LV_LABEL_LONG_SCROLL_CIRCULAR : LV_LABEL_LONG_DOT);
        char tag[24];
        if(mic && pcm->input.gate && pcm->input.muted)
            snprintf(tag, sizeof(tag), "已静音");
        else if(mic && pcm->input.gain && !pcm->input.automatic)
            snprintf(tag, sizeof(tag), "增益 %u%%", pcm->input.percent);
        else
            snprintf(tag, sizeof(tag), "PCM %u", pcm->device);
        ui_text_at(line, tag, base_font_14, MUTED, LV_ALIGN_RIGHT_MID, -39, 0);
        ui_text_at(line, LV_SYMBOL_RIGHT, &lv_font_montserrat_12, focused ? WHITE : MUTED, LV_ALIGN_RIGHT_MID, -14, 0);
    }
    if(s->count > rows) {
        int height      = BODY_H * rows / s->count;
        lv_obj_t * rail = ui_box(setting_ui.body, 529, 0, 3, BODY_H, 2, PANEL);
        ui_accent_gradient(ui_box(rail, 0, (BODY_H - height) * s->top / (s->count - rows), 3, height, 2, AZURE),
                           LV_GRAD_DIR_VER);
    }
}
