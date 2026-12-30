#include "backend/device/capture.h"
#include "menus/microphone/microphone.h"

#include <string.h>

int capture_raw(unsigned percent, int minimum, int maximum)
{
    return minimum + (int)(((int64_t)(maximum - minimum) * percent + 50) / 100);
}

unsigned capture_percent(int value, int minimum, int maximum)
{
    int range = maximum - minimum;
    return range > 0 ? (unsigned)(((int64_t)(value - minimum) * 100 + range / 2) / range) : 0;
}

#if !defined(PGS_SETTING_TESTS_ONLY) && (!defined(PC_SIM) || !PC_SIM)
#include <alsa/asoundlib.h>
#include <glib.h>
#include <sys/stat.h>

typedef struct
{
    snd_ctl_elem_value_t * value;
    int min, max, raw;
    unsigned channels;
    bool writable, absent;
} control_t;

/* Only expose a single unambiguous value. Never flatten different L/R
 * levels, unmute one side of a mixed switch, or overwrite a stepped scale. */
static bool read_control(snd_ctl_t * ctl, const char * name, bool gate, control_t * c)
{
    snd_ctl_elem_info_t * info;
    snd_ctl_elem_info_alloca(&info);
    snd_ctl_elem_info_set_interface(info, SND_CTL_ELEM_IFACE_MIXER);
    snd_ctl_elem_info_set_name(info, name);
    int rc    = snd_ctl_elem_info(ctl, info);
    c->absent = rc == -ENOENT;
    if(rc < 0 || !snd_ctl_elem_info_is_readable(info) || snd_ctl_elem_info_is_inactive(info)) return false;
    c->channels = snd_ctl_elem_info_get_count(info);
    c->writable = snd_ctl_elem_info_is_writable(info);
    if(!c->channels || c->channels > 2) return false;
    if(gate) {
        if(snd_ctl_elem_info_get_type(info) != SND_CTL_ELEM_TYPE_BOOLEAN) return false;
    } else {
        if(snd_ctl_elem_info_get_type(info) != SND_CTL_ELEM_TYPE_INTEGER || snd_ctl_elem_info_get_step(info) > 1 ||
           snd_ctl_elem_info_get_min(info) < -65535 || snd_ctl_elem_info_get_max(info) > 65535 ||
           snd_ctl_elem_info_get_min(info) >= snd_ctl_elem_info_get_max(info))
            return false;
        c->min = snd_ctl_elem_info_get_min(info);
        c->max = snd_ctl_elem_info_get_max(info);
    }
    /* ALSA can publish the same label at multiple indices. Do not
     * silently choose index zero in that case. */
    snd_ctl_elem_info_clear(info);
    snd_ctl_elem_info_set_interface(info, SND_CTL_ELEM_IFACE_MIXER);
    snd_ctl_elem_info_set_name(info, name);
    snd_ctl_elem_info_set_index(info, 1);
    if(snd_ctl_elem_info(ctl, info) != -ENOENT) return false;
    snd_ctl_elem_value_clear(c->value);
    snd_ctl_elem_value_set_interface(c->value, SND_CTL_ELEM_IFACE_MIXER);
    snd_ctl_elem_value_set_name(c->value, name);
    if(snd_ctl_elem_read(ctl, c->value) < 0) return false;
    for(unsigned i = 0; i < c->channels; i++) {
        long raw = gate ? snd_ctl_elem_value_get_boolean(c->value, i) : snd_ctl_elem_value_get_integer(c->value, i);
        if((i && c->raw != raw) || (!gate && (raw < c->min || raw > c->max))) return false;
        c->raw = raw;
    }
    return true;
}

static bool present(const audio_pcm_t * pcm)
{
    char path[80];
    snprintf(path, sizeof(path), "/sys/class/sound/pcmC%uD%uc", pcm->index, pcm->device);
    struct stat st;
    if(!pcm->instance || stat(path, &st) || pcm->instance != st.st_ino) return false;
    snprintf(path, sizeof(path), "/dev/snd/pcmC%uD%uc", pcm->index, pcm->device);
    return !stat(path, &st) && S_ISCHR(st.st_mode) &&
           pcm->node_time == (uint64_t)st.st_ctim.tv_sec * 1000000000u + st.st_ctim.tv_nsec;
}

static bool controls(snd_ctl_t * ctl, audio_pcm_t * pcm, const input_command_t * cmd, const int * cancel)
{
    snd_ctl_card_info_t * card;
    snd_ctl_card_info_alloca(&card);
    if(snd_ctl_card_info(ctl, card) < 0 || snd_ctl_card_info_get_card(card) != pcm->index ||
       strcmp(snd_ctl_card_info_get_id(card), pcm->card) || !present(pcm))
        return false;
    bool usb = !strcmp(snd_ctl_card_info_get_driver(card), "USB-Audio");
    if(!usb) {
        g_autofree char * model = NULL;
        if(strcmp(pcm->card, "rk3506acodecmic") ||
           !g_file_get_contents("/proc/device-tree/model", &model, NULL, NULL) ||
           strcmp(model, "PhageStudio EScreen 2.29"))
            return false;
    }
    control_t gain = {0}, gate = {0}, agc = {0};
    snd_ctl_elem_value_alloca(&gain.value);
    snd_ctl_elem_value_alloca(&gate.value);
    snd_ctl_elem_value_alloca(&agc.value);
    /* On RK3506, "ADC Switch" toggles AGC, not a microphone mute. */
    bool agc_known       = read_control(ctl, usb ? "Auto Gain Control" : "ADC Switch", true, &agc);
    pcm->input.automatic = agc_known && agc.raw;
    if(usb && agc.absent) agc_known = true;
    const char * gain_name = usb ? "Mic Capture Volume" : "Digital Gain Volume";
    const char * gate_name = "Mic Capture Switch";
    pcm->input.gain        = agc_known && read_control(ctl, gain_name, false, &gain) && gain.writable;
    if(pcm->input.gain) pcm->input.percent = capture_percent(gain.raw, gain.min, gain.max);
    pcm->input.gate = usb && read_control(ctl, gate_name, true, &gate) && gate.writable;
    if(pcm->input.gate) pcm->input.muted = !gate.raw;
    if(!cmd) return true;
    bool mute     = cmd->op == INPUT_SET_MUTE;
    control_t * c = mute ? &gate : &gain;
    if(mute) {
        if(!pcm->input.gate || cmd->value > 1 || pcm->input.muted != cmd->target.input.muted) return false;
    } else if(cmd->op != INPUT_SET_GAIN || !pcm->input.gain || pcm->input.automatic || cmd->value > 100 ||
              cmd->value % 5 || pcm->input.percent != cmd->target.input.percent)
        return false;
    int raw = mute ? !cmd->value : capture_raw(cmd->value, c->min, c->max);
    for(unsigned i = 0; i < c->channels; i++) {
        if(mute)
            snd_ctl_elem_value_set_boolean(c->value, i, raw);
        else
            snd_ctl_elem_value_set_integer(c->value, i, raw);
    }
    if(g_atomic_int_get(cancel) || !present(pcm) || snd_ctl_elem_write(ctl, c->value) < 0) return false;
    if(!read_control(ctl, mute ? gate_name : gain_name, mute, c) || !present(pcm)) {
        pcm->input.gain = pcm->input.gate = false;
        return false;
    }
    if(mute)
        pcm->input.muted = !c->raw;
    else
        pcm->input.percent = capture_percent(c->raw, c->min, c->max);
    return c->raw == raw;
}

bool capture_probe(audio_inventory_t * list, const mic_filter_t * filter, const input_command_t * command,
                   const int * cancel)
{
    bool applied = command->op == INPUT_NO_WRITE;
    if(list->status != AUDIO_READY || list->partial || !filter->loaded) return applied;
    for(int i = 0; i < list->count; i++) {
        audio_pcm_t * pcm = &list->items[i];
        if(!pcm->capture || pcm->device != 0 || !mic_card_allowed(filter, pcm->card, pcm->device)) continue;
        int inputs = 0;
        for(int j = 0; j < list->count; j++)
            if(list->items[j].capture && list->items[j].index == pcm->index) inputs++;
        if(inputs != 1 || !present(pcm)) continue;
        char name[20];
        snprintf(name, sizeof(name), "hw:%u", pcm->index);
        snd_ctl_t * ctl = NULL;
        if(snd_ctl_open(&ctl, name, SND_CTL_NONBLOCK) < 0) continue;
        bool target = command->op && mic_same_input(pcm, &command->target);
        bool ok     = controls(ctl, pcm, target ? command : NULL, cancel);
        if(target) applied = ok;
        snd_ctl_close(ctl);
    }
    return applied;
}
#endif
