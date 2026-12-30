#include "backend/device/playback.h"

static bool level_matches(const mixer_values_t * v, long level)
{
    return v->left == level && v->right == level;
}

/* The board profile has 101 softvol positions (-50..0 dB). Zero on both
 * channels emits digital silence. The codec's independent SDP gate also
 * protects the output while the last nonzero level is being restored. */
playback_status_t playback_transfer(const playback_io_t * io, playback_target_t target, bool apply)
{
    mixer_values_t v;
    if(target.volume > 100 || !io->read(io->context, &v)) return PLAYBACK_FAILED;
    bool silent = target.muted || !target.volume;
    long level  = silent ? 0 : playback_softvol(target.volume);
    if(v.gated == silent && level_matches(&v, level)) return PLAYBACK_MATCH;
    if(!apply) return PLAYBACK_DIFFERENT;

    /* On a mute request still try digital silence if the gate write fails.
     * Never roll a failed mute back to an audible level. */
    if(silent && !v.gated && io->current(io->context)) io->gate(io->context, true);
    if(!level_matches(&v, level)) {
        if(!io->current(io->context) || !io->levels(io->context, level)) return PLAYBACK_FAILED;
    }
    if(!io->read(io->context, &v) || !level_matches(&v, level)) return PLAYBACK_FAILED;
    if(!silent && v.gated) {
        if(!io->current(io->context) || !io->gate(io->context, false) || !io->read(io->context, &v))
            return PLAYBACK_FAILED;
    }
    return v.gated == silent && level_matches(&v, level) ? PLAYBACK_MATCH : PLAYBACK_FAILED;
}

#if !defined(PGS_SETTING_TESTS_ONLY) && (!defined(PC_SIM) || !PC_SIM)
#include <alsa/asoundlib.h>
#include <glib.h>
#include <string.h>

typedef struct
{
    snd_ctl_t * ctl;
    snd_ctl_elem_value_t *volume, *mute;
    const int * generation;
    int expected;
} mixer_t;

static bool current(void * context)
{
    mixer_t * m = context;
    return g_atomic_int_get(m->generation) == m->expected;
}

static bool read_controls(void * context, mixer_values_t * v)
{
    mixer_t * m = context;
    if(snd_ctl_elem_read(m->ctl, m->volume) < 0 || snd_ctl_elem_read(m->ctl, m->mute) < 0) return false;
    v->left  = snd_ctl_elem_value_get_integer(m->volume, 0);
    v->right = snd_ctl_elem_value_get_integer(m->volume, 1);
    v->gated = snd_ctl_elem_value_get_boolean(m->mute, 0);
    return true;
}

static bool write_levels(void * context, long level)
{
    mixer_t * m = context;
    snd_ctl_elem_value_set_integer(m->volume, 0, level);
    snd_ctl_elem_value_set_integer(m->volume, 1, level);
    return snd_ctl_elem_write(m->ctl, m->volume) >= 0;
}

static bool write_gate(void * context, bool on)
{
    mixer_t * m = context;
    snd_ctl_elem_value_set_boolean(m->mute, 0, on);
    return snd_ctl_elem_write(m->ctl, m->mute) >= 0;
}

static bool control(snd_ctl_t * ctl, snd_ctl_elem_value_t * value, const char * name, bool gate)
{
    snd_ctl_elem_info_t * info;
    snd_ctl_elem_info_alloca(&info);
    snd_ctl_elem_info_set_interface(info, SND_CTL_ELEM_IFACE_MIXER);
    snd_ctl_elem_info_set_name(info, name);
    if(snd_ctl_elem_info(ctl, info) < 0 || !snd_ctl_elem_info_is_readable(info) ||
       !snd_ctl_elem_info_is_writable(info) || snd_ctl_elem_info_is_inactive(info))
        return false;
    if(gate) {
        if(snd_ctl_elem_info_get_type(info) != SND_CTL_ELEM_TYPE_BOOLEAN || snd_ctl_elem_info_get_count(info) != 1)
            return false;
    } else if(snd_ctl_elem_info_get_type(info) != SND_CTL_ELEM_TYPE_INTEGER || snd_ctl_elem_info_get_count(info) != 2 ||
              snd_ctl_elem_info_get_min(info) != 0 || snd_ctl_elem_info_get_max(info) != 100 ||
              snd_ctl_elem_info_get_step(info) > 1)
        return false;
    snd_ctl_elem_value_set_interface(value, SND_CTL_ELEM_IFACE_MIXER);
    snd_ctl_elem_value_set_name(value, name);
    return true;
}

playback_status_t device_playback(const audio_inventory_t * list, playback_target_t target, bool apply,
                                  const int * generation, int expected)
{
    if(list->status != AUDIO_READY) return PLAYBACK_WAIT;
    g_autofree char * model = NULL;
    gsize size              = 0;
    if(!g_file_get_contents("/proc/device-tree/model", &model, &size, NULL) || size != sizeof(MIC_MODEL_191) ||
       memcmp(model, MIC_MODEL_191, size))
        return PLAYBACK_UNSUPPORTED;
    const audio_pcm_t * output = NULL;
    for(int i = 0; i < list->count; i++) {
        const audio_pcm_t * pcm = &list->items[i];
        if(!pcm->capture && !pcm->device && !strcmp(pcm->card, "rockchipes8311")) output = pcm;
    }
    if(!output) return PLAYBACK_WAIT;
    /* The stock 1.91 default PCM uses a softvol on card 0. If ALSA
     * reordered cards, don't touch the new default or claim it is routed. */
    if(output->index != 0) return PLAYBACK_UNSUPPORTED;
    mixer_t m = {.generation = generation, .expected = expected};
    if(snd_ctl_open(&m.ctl, "hw:rockchipes8311", SND_CTL_NONBLOCK) < 0) return PLAYBACK_FAILED;
    snd_ctl_card_info_t * card;
    snd_ctl_card_info_alloca(&card);
    snd_ctl_elem_value_alloca(&m.volume);
    snd_ctl_elem_value_alloca(&m.mute);
    playback_status_t result = PLAYBACK_UNSUPPORTED;
    if(snd_ctl_card_info(m.ctl, card) >= 0 && snd_ctl_card_info_get_card(card) == output->index &&
       !strcmp(snd_ctl_card_info_get_id(card), output->card) &&
       control(m.ctl, m.volume, "Master Playback Volume", false) && control(m.ctl, m.mute, "DAC SDP MUTE", true)) {
        playback_io_t io = {&m, read_controls, write_levels, write_gate, current};
        result           = playback_transfer(&io, target, apply);
    }
    snd_ctl_close(m.ctl);
    return result;
}
#endif
