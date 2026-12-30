#include "menus/audio/view.h"
#include "ui/controls.h"
#include "menus/sound/mute/option.h"
#include "menus/microphone/mute/option.h"

static ui_pairs_t rows;
static lv_obj_t *mute_focus, *slider, *reading;
static int slider_device;
static lv_obj_t * retry;

static void create(lv_obj_t * root)
{
    retry = ui_box(root, 430, 2, 94, 30, 8, PANEL);
    ui_key_face(retry, "R", base_font_14, 5, 4, 26);
    ui_text_at(retry, "应用音量", base_font_14, WHITE, LV_ALIGN_LEFT_MID, 34, 0);
    ui_clickable(retry, ui_click_key, NAV_SCAN);
    lv_obj_add_flag(retry, LV_OBJ_FLAG_HIDDEN);
}

static void reset(void)
{
    lv_obj_add_flag(retry, LV_OBJ_FLAG_HIDDEN);
}

static const char * feedback_label(const settings_model_t * m)
{
    if(m->sound.mute_focus) return NULL;
    if(m->tile == SOUND_KEYS) return "设置内  ·  导航按键音";
    if(m->tile == SOUND_SYSTEM) return "设置内  ·  保存确认音";
    return NULL;
}

static void playback_status(const settings_model_t * m, unsigned volume)
{
    const settings_data_t * data = &m->data;
    const char * text            = "正在核对声卡";
    bool warn                    = false;
    if(data->playback_busy)
        text = "正在应用音量…";
    else
        switch(data->playback) {
            case PLAYBACK_MATCH:
                if(settings_number(m, KEY_SOUND_MUTE))
                    text = m->backend->stage ? "ES8311  ·  已静音" : "模拟  ·  已静音";
                else if(!volume)
                    text = "媒体音量为 0";
                else if(data->feedback_failed && feedback_label(m)) {
                    text = "提示音播放失败";
                    warn = true;
                } else if(feedback_label(m))
                    text = feedback_label(m);
                else
                    text = m->backend->stage ? "ES8311  ·  音量已同步" : "模拟  ·  音量已同步";
                break;
            case PLAYBACK_WAIT: text = "仅保存偏好  ·  等待输出设备"; break;
            case PLAYBACK_UNSUPPORTED: text = "仅保存偏好  ·  不支持本机控制"; break;
            case PLAYBACK_FAILED:
            case PLAYBACK_DIFFERENT:
                warn = true;
                text = data->playback == PLAYBACK_FAILED ? "声卡操作未确认" : "声卡与偏好不一致";
                if(!data->preferences.notice) {
                    lv_obj_align(setting_ui.status, LV_ALIGN_RIGHT_MID, -102, 0);
                    lv_obj_remove_flag(retry, LV_OBJ_FLAG_HIDDEN);
                }
                break;
            default: break;
        }
    lv_label_set_text(setting_ui.status, text);
    if(warn) lv_obj_set_style_text_color(setting_ui.status, lv_color_hex(0xff928f), 0);
}

static const settings_item_t * mute_item(void)
{
    return setting_ui.model.page == PAGE_MICROPHONE ? &mic_mute_option : &mute_option;
}

static void show_focus(void)
{
    settings_model_t * m = &setting_ui.model;
    int focus            = audio_state(m)->mute_focus ? AUDIO_MUTE : m->tile;
    bool muted           = settings_number(m, mute_item()->key);
    lv_obj_update_flag(mute_focus, LV_OBJ_FLAG_HIDDEN, focus != AUDIO_MUTE);
    ui_pairs_focus(&rows, focus);
    if(focus == AUDIO_LEVEL)
        ui_adjust_footer(true);
    else
        lv_label_set_text(setting_ui.hint_enter, focus == AUDIO_DEVICE ? "进入"
                                                 : focus == AUDIO_MUTE ? (muted ? "取消静音" : "静音")
                                                                       : "切换");
}

static void status(unsigned volume)
{
    const settings_model_t * m = &setting_ui.model;
    int id                     = audio_current_device(m);
    lv_obj_t * label           = setting_ui.status;
    lv_obj_set_style_text_color(label, lv_color_hex(MUTED), 0);
    if(m->write_failed) {
        lv_obj_set_style_text_color(label, lv_color_hex(0xff928f), 0);
        lv_label_set_text(label, "设置未保存，请重试");
    } else if(m->data.preferences.dragging) {
        bool audible = volume && !settings_number(m, KEY_SOUND_MUTE) &&
                       (!m->data.audio.status || m->data.playback == PLAYBACK_MATCH);
        lv_label_set_text(label, audible ? "松开后试听" : "松开后应用音量");
    } else if(m->tile == SOUND_VOLUME && !m->sound.mute_focus && m->data.feedback_failed && volume &&
              !settings_number(m, KEY_SOUND_MUTE) && (!m->data.audio.status || m->data.playback == PLAYBACK_MATCH)) {
        lv_obj_set_style_text_color(label, lv_color_hex(0xff928f), 0);
        lv_label_set_text(label, "声音播放失败，点按滑条重试");
    } else if(m->data.audio.status) {
        playback_status(m, volume);
    } else if(settings_number(m, mute_item()->key)) {
        lv_obj_set_style_text_color(label, lv_color_hex(CONNECTED), 0);
        lv_label_set_text_fmt(label, "已静音  ·  %s", bt_output_name(&m->bt));
    } else if(!volume) {
        lv_label_set_text(label, "媒体音量为 0");
    } else if(feedback_label(m)) {
        lv_label_set_text(label, m->data.feedback_failed ? "提示音播放失败" : feedback_label(m));
    } else if(id >= BT_CAPACITY) {
        lv_label_set_text(label, "本机输出");
    } else {
        const bt_device_t * d = &m->bt.state.devices[id];
        if(d->battery >= 0)
            lv_label_set_text_fmt(label, "蓝牙%s  ·  电量 %d%%", bt_type_name(d->type), d->battery);
        else
            lv_label_set_text_fmt(label, "蓝牙%s", bt_type_name(d->type));
    }
}

void audio_mute_switch(void)
{
    settings_model_t * m = &setting_ui.model;
    bool muted           = settings_number(m, mute_item()->key);
    lv_obj_t * side      = ui_box(setting_ui.body, 12, 0, 102, BODY_H, 0, NO_FILL);
    if(settings_can_edit(m, mute_item()->key))
        ui_clickable(side, ui_click_item, m->page == PAGE_MICROPHONE ? MIC_MUTE : SOUND_MUTE);
    lv_obj_t * icon = ui_icon(side, m->home, 51, 62, RADIO_ICON);
    if(muted) lv_obj_set_style_opa(icon, LV_OPA_50, 0);
    lv_obj_t * button = ui_box(side, 2, 112, 98, 38, 11, NO_FILL);
    mute_focus        = ui_radio_focus(button, 11);
    lv_obj_update_flag(mute_focus, LV_OBJ_FLAG_HIDDEN, !audio_state(m)->mute_focus);
    ui_text_at(button, mute_item()->label, base_font_14, WHITE, LV_ALIGN_LEFT_MID, 8, 0);
    ui_radio_switch(button, muted, 22, 19, 0);
}

static void volume_event(lv_event_t * event)
{
    if(setting_ui.dirty) return;
    settings_model_t * m = &setting_ui.model;
    lv_event_code_t code = lv_event_get_code(event);
    if(code == LV_EVENT_PRESSED) {
        m->data.preferences.dragging = true;
        if(settings_select(m, AUDIO_LEVEL)) {
            m->write_failed = false;
            show_focus();
        }
    } else if(code == LV_EVENT_PRESS_LOST) {
        m->data.preferences.dragging = false;
        setting_ui.dirty             = true;
    } else if(code == LV_EVENT_VALUE_CHANGED || code == LV_EVENT_RELEASED) {
        unsigned level = lv_slider_get_value(slider) * settings_item(m, AUDIO_LEVEL).step;
        if(code == LV_EVENT_RELEASED) {
            m->data.preferences.dragging = false;
            /* A tap on the current position is also a request to hear it.
             * Don't write the preference again just to trigger playback. */
            if(slider_device == audio_current_device(m) && audio_set_level(m, level)) m->sound.preview = VOLUME_RELEASE;
            settings_flush(m);
            setting_ui.dirty = true;
        } else {
            lv_label_set_text_fmt(reading, "%u%%", level);
            status(level);
        }
    }
}

static void volume_row(const settings_model_t * m)
{
    lv_obj_t * line      = rows.line[AUDIO_LEVEL];
    settings_item_t item = settings_item(m, AUDIO_LEVEL);
    unsigned level       = settings_clamp_level(&item, settings_number(m, item.key));
    status(level);
    ui_box(line, UI_TRACK_X, 17, UI_TRACK_WIDTH, 6, 3, 0x3c3d49);
    slider_device = audio_current_device(m);
    slider        = ui_level_slider(line, AUDIO_LEVEL, settings_can_edit(m, item.key) ? volume_event : NULL);
    lv_obj_null_on_delete(&slider);
    lv_slider_set_value(slider, level / item.step, LV_ANIM_OFF);
    reading = ui_text_at(line, "", base_font_16, WHITE, LV_ALIGN_RIGHT_MID, -14, 0);
    lv_label_set_text_fmt(reading, "%u%%", level);
}

static void show(void)
{
    settings_model_t * m = &setting_ui.model;
    if(audio_state(m)->picking) {
        audio_devices_show();
        return;
    }
    audio_mute_switch();
    ui_pairs_create(&rows, -1);
    volume_row(m);
    lv_obj_t * line = rows.line[AUDIO_DEVICE];
    char text[16];
    lv_obj_t * name =
        ui_text_at(line, settings_value(m, AUDIO_DEVICE, text), base_font_14, MUTED, LV_ALIGN_RIGHT_MID, -36, 0);
    lv_obj_set_style_max_width(name, 250, 0);
    lv_label_set_long_mode(name, LV_LABEL_LONG_SCROLL_CIRCULAR);
    ui_text_at(line, LV_SYMBOL_RIGHT, &lv_font_montserrat_12, MUTED, LV_ALIGN_RIGHT_MID, -15, 0);
    for(int row = AUDIO_FIRST_SWITCH; row <= AUDIO_SECOND_SWITCH; row++)
        ui_radio_switch(rows.line[row], settings_number(m, settings_item(m, row).key), 22, 165, 0);
    show_focus();
}

static bool refresh(void)
{
    return slider && lv_obj_has_state(slider, LV_STATE_PRESSED) &&
           slider_device == audio_current_device(&setting_ui.model);
}

const settings_view_t audio_view = {.create = create, .reset = reset, .refresh = refresh, .show = show};
