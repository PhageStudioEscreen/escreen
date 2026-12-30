#include "settings_model.h"

#include <string.h>

_Static_assert((int)AUDIO_PCM_LIMIT <= (int)MIC_SOURCE_COUNT, "Audio list exceeds row capacity");

static bool matches(const settings_model_t * m, const audio_pcm_t * pcm, bool capture)
{
    if(pcm->capture != capture) return false;
    if(!capture) return true;
    return mic_card_allowed(&m->mic_filter, pcm->card, pcm->device);
}

const char * audio_card_name(const audio_pcm_t * pcm)
{
    if(!strcmp(pcm->card, "rockchipes8311")) return "ES8311";
    if(!strcmp(pcm->card, "rk3506acodecmic")) return "ACODEC";
    return pcm->card;
}

const char * audio_inventory_summary(const settings_model_t * m, bool capture)
{
    const audio_inventory_t * list = &m->data.audio;
    if(list->status == AUDIO_PROBING) return "正在检测音频设备";
    if(list->status != AUDIO_READY) return "无法读取音频设备";
    if(capture && !m->mic_filter.loaded) return "输入规则不可用";
    const audio_pcm_t * one = NULL;
    for(int i = 0; i < list->count; i++) {
        if(!matches(m, &list->items[i], capture)) continue;
        if(one) return capture ? "多个输入设备" : "多个输出设备";
        one = &list->items[i];
    }
    if(one) return audio_card_name(one);
    if(list->partial) return "设备信息不完整";
    return capture ? "暂无可用麦克风" : "暂无输出设备";
}

static void focus_row(settings_audio_t * s, int row)
{
    s->focus = row;
    if(!s->count) s->pcm = (audio_pcm_t){0};
    if(row < s->top) s->top = row;
    if(row >= s->top + AUDIO_VISIBLE_ROWS) s->top = row + 1 - AUDIO_VISIBLE_ROWS;
    if(s->top > s->count - AUDIO_VISIBLE_ROWS) s->top = s->count - AUDIO_VISIBLE_ROWS;
    if(s->top < 0) s->top = 0;
}

const char * audio_trial_blocked(const settings_model_t * m)
{
    const settings_audio_t * s = &m->sound;
    const settings_data_t * d  = &m->data;
    if(m->page != PAGE_SOUND || !s->picking || !s->pcm_detail || s->pcm.capture ||
       strcmp(s->pcm.card, "rockchipes8311") || s->pcm.device || s->pcm.index || !s->pcm.instance)
        return "此设备不支持试听";
    if(d->audio_suspended || d->audio.status != AUDIO_READY || d->audio.partial ||
       (m->backend->stage && !d->preferences.available) || d->preferences.failed)
        return "无法确认输出设备";
    if(d->preferences.busy || d->playback_busy || d->playback == PLAYBACK_CHECKING) return "正在核对声卡…";
    if(settings_number(m, KEY_SOUND_MUTE)) return "已静音，无法试听";
    if(!settings_number(m, KEY_SOUND_VOLUME)) return "媒体音量为 0";
    if(d->playback != PLAYBACK_MATCH) return "请先返回声音页核对音量";
    return NULL;
}

void audio_inventory_refresh(settings_model_t * m)
{
    settings_audio_t * s           = audio_state(m);
    const audio_inventory_t * list = &m->data.audio;
    int keep                       = -1;
    s->count                       = 0;
    if(list->status == AUDIO_READY) {
        for(int i = 0; i < list->count; i++) {
            const audio_pcm_t * pcm = &list->items[i];
            if(!matches(m, pcm, m->page == PAGE_MICROPHONE)) continue;
            if(pcm->device == s->pcm.device && !strcmp(pcm->card, s->pcm.card)) keep = s->count;
            s->ids[s->count++] = i;
        }
    }
    if(keep >= 0 && s->pcm_detail && s->pcm.capture && s->pcm.instance &&
       !mic_same_input(&s->pcm, &list->items[s->ids[keep]]))
        keep = -1;
    if(s->trial != TRIAL_IDLE &&
       (keep < 0 || s->pcm.instance != list->items[s->ids[keep]].instance ||
        s->pcm.node_time != list->items[s->ids[keep]].node_time || s->pcm.index != list->items[s->ids[keep]].index))
        s->trial = TRIAL_IDLE;
    if(keep < 0) s->pcm_detail = s->mute_focus = false;
    if(s->count || !mic_filtered_count(m)) s->diagnostics = false;
    focus_row(s, keep < 0 ? 0 : keep);
    if(s->count) s->pcm = list->items[s->ids[s->focus]];
    if(s->pcm_detail && s->pcm.capture) {
        if(!s->pcm.input.gate)
            s->mute_focus = false;
        else if(!s->pcm.input.gain || s->pcm.input.automatic)
            s->mute_focus = true;
    }
}

bool audio_inventory_select(settings_model_t * m, int row)
{
    settings_audio_t * s = audio_state(m);
    if(m->page == PAGE_MICROPHONE) {
        if(row == MIC_INPUT_INFO) return !s->count && mic_filtered_count(m) > 0;
        if(s->pcm_detail && row == MIC_INPUT_SWITCH && s->pcm.input.gate) {
            s->mute_focus = true;
            return true;
        }
    }
    if(s->pcm_detail || row < 0 || row >= s->count) return false;
    focus_row(s, row);
    s->pcm = m->data.audio.items[s->ids[row]];
    return true;
}

bool audio_inventory_input(settings_model_t * m, settings_key_t key)
{
    settings_audio_t * s = audio_state(m);
    if(m->page == PAGE_MICROPHONE) {
        if(key == NAV_SCAN) {
            m->data.request_audio = true;
            m->data.input_failed  = false;
            return true;
        }
        if(!s->count && mic_filtered_count(m) && (key == NAV_ENTER || (key == NAV_RIGHT && !s->diagnostics))) {
            s->diagnostics = !s->diagnostics;
            return true;
        }
        if(s->diagnostics && (key == NAV_LEFT || key == NAV_BACK)) {
            s->diagnostics = false;
            return true;
        }
        if(s->pcm_detail) {
            if(key == NAV_BACK) {
                s->pcm_detail = s->mute_focus = false;
                m->data.input_failed          = false;
                return true;
            }
            const audio_pcm_t * p = &s->pcm;
            bool gain             = p->input.gain && !p->input.automatic;
            if(gain || p->input.gate) {
                if(m->data.input_command.op) return true;
                if((key == NAV_UP || key == NAV_DOWN) && gain && p->input.gate)
                    s->mute_focus = !s->mute_focus;
                else if(key == NAV_ENTER && s->mute_focus)
                    mic_adjust(m, INPUT_SET_MUTE, !p->input.muted);
                else if((key == NAV_LEFT || key == NAV_RIGHT) && gain && !s->mute_focus) {
                    int level = p->input.percent;
                    level     = key == NAV_LEFT ? ((level + 4) / 5 - 1) * 5 : (level / 5 + 1) * 5;
                    if(level >= 0 && level <= 100) mic_adjust(m, INPUT_SET_GAIN, level);
                }
                return true;
            }
        }
    }
    if(m->page == PAGE_SOUND && s->pcm_detail) {
        if(key == NAV_ENTER) {
            if(s->trial == TRIAL_PLAYING || s->trial == TRIAL_REQUESTED)
                s->trial = TRIAL_IDLE;
            else if(!audio_trial_blocked(m))
                s->trial = TRIAL_REQUESTED;
            return true;
        }
        if(key == NAV_BACK || key == NAV_LEFT) s->trial = TRIAL_IDLE;
    }
    if(key == NAV_BACK || key == NAV_LEFT) {
        if(s->pcm_detail)
            s->pcm_detail = false;
        else if(m->page == PAGE_SOUND)
            s->picking = false;
        else
            return false;
    } else if(key == NAV_SCAN)
        m->data.request_audio = true;
    else if(s->count && !s->pcm_detail) {
        if(key == NAV_UP || key == NAV_DOWN)
            audio_inventory_select(m, settings_cycle(s->focus, s->count, key == NAV_UP ? -1 : 1));
        else if(key == NAV_RIGHT || key == NAV_ENTER) {
            s->pcm_detail = true;
            if(m->page == PAGE_MICROPHONE) {
                m->data.input_failed = false;
                s->mute_focus        = s->pcm.input.gate && (!s->pcm.input.gain || s->pcm.input.automatic);
            }
        }
    }
    return true;
}
