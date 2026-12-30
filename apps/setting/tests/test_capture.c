#include "settings_model.h"
#include "backend/device/capture.h"

#include <assert.h>
#include <string.h>

static settings_model_t model;

static void key(settings_key_t key)
{
    assert(settings_input(&model, key));
}

static void poll_input(void)
{
    assert(model.data.input_command.op);
    assert(settings_tick(&model, 30));
    assert(!model.data.input_command.op);
}

int main(void)
{
    for(int i = 0; i <= 100; i += 5) {
        int raw = capture_raw(i, 0, 127);
        assert(raw >= 0 && raw <= 127 && capture_percent(raw, 0, 127) == (unsigned)i);
        assert(capture_percent(capture_raw(i, -80, 20), -80, 20) == (unsigned)i);
    }
    settings_init(&model);
    model.mic_filter =
        (mic_filter_t){.loaded = true, .count = 2, .excluded = {{"rockchipes8311", 0}, {"rk3506acodecmic", -1}}};
    audio_inventory_t * list = &model.data.audio;
    *list                    = (audio_inventory_t){.status = AUDIO_READY,
                                                   .count  = 2,
                                                   .items  = {{.card = "rockchipes8311", .capture = true, .instance = 1},
                                                              {.card = "rk3506acodecmic", .capture = true, .instance = 2}}};
    while(model.home < HOME_COUNT && settings_home[model.home] != PAGE_MICROPHONE) model.home++;
    assert(model.home < HOME_COUNT);
    key(NAV_ENTER);
    settings_audio_t * s = &model.microphone;
    assert(!s->count && mic_filtered_count(&model) == 2);
    assert(settings_select(&model, MIC_INPUT_INFO));
    key(NAV_ENTER);
    assert(s->diagnostics && !s->pcm_detail);
    key(NAV_SCAN);
    key(NAV_BACK);
    assert(!s->diagnostics && model.page == PAGE_MICROPHONE);
    assert(!mic_adjust(&model, INPUT_SET_GAIN, 50));
    key(NAV_ENTER);
    audio_pcm_t * p = &list->items[list->count++];
    *p              = (audio_pcm_t){.card     = "USB_Mic",
                                    .index    = 4,
                                    .capture  = true,
                                    .instance = 123,
                                    .input    = {.gain = true, .gate = true, .percent = 50}};
    audio_inventory_refresh(&model);
    assert(s->count == 1 && !s->diagnostics && s->pcm.instance == 123);
    key(NAV_ENTER);
    assert(s->pcm_detail && !s->mute_focus);
    assert(!mic_adjust(&model, INPUT_SET_GAIN, 53) && !mic_adjust(&model, INPUT_SET_GAIN, 105));
    uint8_t volume = settings_number(&model, KEY_SOUND_VOLUME);
    uint8_t mute   = settings_number(&model, KEY_SOUND_MUTE);
    key(NAV_RIGHT);
    assert(s->pcm.input.percent == 50 && !mic_adjust(&model, INPUT_SET_GAIN, 65));
    poll_input();
    assert(s->pcm.input.percent == 55 && !model.data.input_failed);
    key(NAV_DOWN);
    key(NAV_ENTER);
    poll_input();
    assert(s->pcm.input.muted);
    key(NAV_UP);
    key(NAV_LEFT);
    poll_input();
    assert(s->pcm.input.muted && s->pcm.input.percent == 50);
    assert(settings_number(&model, KEY_SOUND_VOLUME) == volume && settings_number(&model, KEY_SOUND_MUTE) == mute);
    assert(settings_select(&model, MIC_INPUT_SWITCH));
    key(NAV_ENTER);
    poll_input();
    assert(!s->pcm.input.muted);
    p->input.automatic = true;
    audio_inventory_refresh(&model);
    assert(!mic_adjust(&model, INPUT_SET_GAIN, 30));
    p->input.automatic = false;
    audio_inventory_refresh(&model);
    assert(mic_adjust(&model, INPUT_SET_GAIN, 70));
    /* Same ALSA name, index and device, but not the original PCM object. */
    p->node_time++;
    poll_input();
    assert(model.data.input_failed && !s->pcm_detail && p->input.percent == 50);
    key(NAV_ENTER);
    assert(mic_adjust(&model, INPUT_SET_GAIN, 75));
    list->count--;
    poll_input();
    assert(!s->pcm_detail && !s->count && model.data.input_failed);
    model.mic_filter.loaded = false;
    audio_inventory_refresh(&model);
    assert(!mic_filtered_count(&model) && !settings_select(&model, MIC_INPUT_INFO));
    key(NAV_BACK);
    assert(model.page == PAGE_HOME);
    return 0;
}
