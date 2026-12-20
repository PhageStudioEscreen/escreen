/* Exercise the installed board rules and device-scoped controls without ALSA. */
#include "settings_model.h"

#include <assert.h>
#include <stdio.h>
#include <string.h>

enum {
    AEC        = MIC_LOCAL_BASE,
    INTERNAL   = MIC_LOCAL_BASE + 1,
    EXTRA      = MIC_LOCAL_BASE + 2,
    HEADPHONES = 3,
    SPEAKER    = 7,
    STUDIO_MIC = 18,
    HEADSET    = 20
};
static const char model_229[] = "PhageStudio EScreen 2.29";
static settings_model_t m;
static bt_snapshot_t * const bt = &m.bt.state;

static void key(settings_key_t k)
{
    assert(settings_input(&m, k));
}

static void click(int id)
{
    assert(settings_select(&m, id));
    key(NAV_ENTER);
}

static void open_page(settings_page_t page)
{
    assert(m.page == PAGE_HOME);
    int i = 0;
    while(i < HOME_COUNT && settings_home[i] != page) i++;
    click(i);
    assert(m.page == page);
}

static void init(const char * model)
{
    settings_init(&m);
    FILE * f = fopen("resources/config.json", "rb");
    assert(f);
    char text[4096];
    size_t count = fread(text, 1, sizeof(text) - 1, f);
    assert(feof(f) && !ferror(f));
    fclose(f);
    text[count] = 0;
    assert(mic_filter_parse(&m.mic_filter, text, model));
}

static void check_filter(void)
{
    init(MIC_MODEL_191);
    assert(!mic_input_available(&m, AEC) && !mic_use_input(&m, AEC));
    assert(!mic_input_available(&m, INTERNAL) && !mic_use_input(&m, INTERNAL));
    assert(mic_current_input(&m) == MIC_NONE);
    m.data.capture[1].card = "rk3506acodecmic";
    assert(!mic_input_available(&m, INTERNAL));
    m.data.capture[0].name = "内置麦克风"; /* do not trust the UI name */
    assert(!mic_input_available(&m, AEC));
    m.data.capture[0].card = "rockchipes8311";
    assert(!mic_input_available(&m, AEC));
    m.data.capture[0].device = 1;
    assert(mic_input_available(&m, AEC)); /* different PCM on this card */
    m.data.capture[0].card = "Loopback";
    assert(!mic_input_available(&m, AEC));
    m.data.capture[0].card = "LoopbackOther";
    assert(mic_input_available(&m, AEC)); /* not a prefix filter */
    init(NULL);
    assert(mic_current_input(&m) == MIC_NONE);
    init(model_229);
    assert(mic_current_input(&m) == INTERNAL && !mic_input_available(&m, AEC));
    assert(!strcmp(mic_input_name(&m, INTERNAL), "内置麦克风"));
    m.data.capture[1].card = "rk3506acodecmic";
    assert(mic_input_available(&m, INTERNAL));
    assert(mic_filter_parse(&m.mic_filter, "{\"microphone\":{\"excluded_inputs\":[]}}", model_229));
    assert(mic_input_available(&m, AEC));
    assert(!mic_input_available(&m, MIC_NONE) && !mic_input_available(&m, -1));
    const char * bad[] = {NULL,
                          "",
                          "[]",
                          "{}",
                          "{",
                          "{\"microphone\":{\"excluded_inputs\":false}}",
                          "{\"microphone\":{\"excluded_inputs\":[{\"card\":\"\"}]}}",
                          "{\"microphone\":{\"excluded_inputs\":[{\"card\":\"a\",\"model\":191}]}}",
                          "{\"microphone\":{\"excluded_inputs\":[{\"card\":\"a\"},{\"card\":\"b\",\"device\":-1}]}}",
                          "{\"microphone\":{\"excluded_inputs\":[{\"card\":\"a\",\"device\":0.5}]}}",
                          "{\"microphone\":{\"excluded_inputs\":[]}}garbage"};
    for(unsigned i = 0; i < sizeof(bad) / sizeof(bad[0]); i++) {
        assert(!mic_filter_parse(&m.mic_filter, bad[i], MIC_MODEL_191));
        assert(mic_current_input(&m) == MIC_NONE && !m.mic_filter.count);
    }
}

static void check_191(void)
{
    init(MIC_MODEL_191); /* both PCMs enumerate, neither is a usable mic */
    bt->devices[SPEAKER].connected = true;
    bt->audio_output               = SPEAKER;
    open_page(PAGE_MICROPHONE);
    char text[SETTINGS_SUMMARY_SIZE];
    assert(!strcmp(settings_summary(&m, text), "无可用麦克风") && !m.microphone.count);
    assert(!settings_select(&m, MIC_MUTE) && !settings_select(&m, INTERNAL));
    key(NAV_UP);
    key(NAV_RIGHT);
    key(NAV_ENTER);
    key(NAV_SCAN);
    assert(!audio_set_level(&m, 30) && !settings_number(&m, KEY_MIC_MUTE));
    assert(bt->audio_output == SPEAKER && bt->flow.op == BT_IDLE);
    m.data.capture[2] = (mic_capture_t){.card = "usb-capture", .name = "USB 麦克风"};
    assert(settings_tick(&m, 1));
    assert(m.microphone.count == 1 && m.microphone.focus == EXTRA);
    key(NAV_ENTER);
    assert(mic_in_detail(&m) && !mic_is_builtin(&m, EXTRA));
    assert(!settings_select(&m, MIC_ECHO_CANCELLATION) && !settings_select(&m, MIC_AUTO_GAIN));
    key(NAV_LEFT);
    assert(settings_number(&m, KEY_MIC_GAIN) == 55);
    m.data.capture[2] = (mic_capture_t){0};
    assert(settings_tick(&m, 1) && !mic_in_detail(&m) && !m.microphone.count);
    key(NAV_BACK);
    open_page(PAGE_SOUND);
    click(SOUND_OUTPUT);
    assert(m.sound.count == 2 && sound_current_output(&m) == SPEAKER);
    click(SOUND_LOCAL);
    assert(bt->audio_output == BT_SYSTEM_AUDIO && bt->devices[SPEAKER].connected);
}

static void check_builtin(void)
{
    init(model_229);
    m.data.capture[2] = (mic_capture_t){.card = "second-mic", .name = "副麦克风", .built_in = true};
    open_page(PAGE_MICROPHONE);
    assert(m.microphone.picking && m.microphone.count == 2);
    assert(!mic_set_gain(&m, 75)); /* list controls cannot adjust a gain */
    key(NAV_UP);
    assert(m.microphone.mute_focus);
    key(NAV_ENTER);
    assert(settings_number(&m, KEY_MIC_MUTE) && !settings_number(&m, KEY_SOUND_MUTE));
    key(NAV_RIGHT);
    assert(!m.microphone.mute_focus && m.microphone.focus == INTERNAL);
    key(NAV_ENTER);
    assert(mic_in_detail(&m) && m.tile == MIC_GAIN);
    key(NAV_RIGHT);
    assert(settings_number(&m, KEY_MIC_GAIN) == 65 && settings_number(&m, KEY_SOUND_VOLUME) == 45);
    assert(mic_set_gain(&m, 73) && settings_number(&m, KEY_MIC_GAIN) == 75);
    click(MIC_AUTO_GAIN);
    assert(!settings_select(&m, MIC_GAIN) && !mic_set_gain(&m, 0));
    key(NAV_UP);
    assert(m.tile == MIC_NOISE_REDUCTION);
    key(NAV_ENTER);
    click(MIC_ECHO_CANCELLATION);
    assert(!settings_number(&m, KEY_MIC_ECHO_CANCELLATION) && !settings_number(&m, KEY_MIC_NOISE_REDUCTION));
    key(NAV_BACK);
    assert(m.microphone.picking && m.microphone.focus == INTERNAL);
    key(NAV_DOWN);
    key(NAV_RIGHT); /* edit inactive input via gear, without changing route */
    assert(mic_in_detail(&m) && m.microphone.focus == EXTRA && mic_current_input(&m) == INTERNAL);
    assert(settings_number(&m, KEY_MIC_GAIN) == 60 && !settings_number(&m, KEY_MIC_AUTO_GAIN));
    assert(settings_number(&m, KEY_MIC_ECHO_CANCELLATION) && settings_number(&m, KEY_MIC_NOISE_REDUCTION));
    key(NAV_LEFT);
    key(NAV_BACK);
    assert(m.microphone.focus == EXTRA);
    key(NAV_ENTER);
    assert(m.microphone.picking && mic_current_input(&m) == EXTRA);
    click(INTERNAL);
    key(NAV_ENTER);
    assert(mic_in_detail(&m) && m.tile == MIC_AUTO_GAIN);
    key(NAV_ENTER);
    assert(!settings_number(&m, KEY_MIC_AUTO_GAIN) && settings_number(&m, KEY_MIC_GAIN) == 75);
    assert(!settings_number(&m, KEY_MIC_ECHO_CANCELLATION) && !settings_number(&m, KEY_MIC_NOISE_REDUCTION));
    assert(settings_number(&m, KEY_MIC_MUTE));
    key(NAV_BACK);
    key(NAV_BACK);
    assert(m.page == PAGE_HOME);
}

static void check_bluetooth_capture(void)
{
    init(MIC_MODEL_191);
    bt->devices[HEADPHONES].connected = true;
    bt->devices[STUDIO_MIC].connected = true;
    bt->devices[STUDIO_MIC].visible   = false;
    bt->devices[SPEAKER].connected    = true;
    bt->audio_output                  = SPEAKER;
    open_page(PAGE_MICROPHONE);
    assert(m.microphone.count == 2 && m.microphone.focus == HEADPHONES);
    assert(!settings_select(&m, AEC) && !settings_select(&m, INTERNAL));
    assert(!settings_select(&m, SPEAKER) && !settings_select(&m, HEADSET));
    click(STUDIO_MIC);
    assert(mic_current_input(&m) == STUDIO_MIC && bt->audio_output == SPEAKER && bt->flow.op == BT_IDLE);
    key(NAV_ENTER);
    assert(mic_in_detail(&m) && m.tile == MIC_GAIN);
    for(int i = MIC_AUTO_GAIN; i <= MIC_NOISE_REDUCTION; i++) assert(!settings_select(&m, i));
    assert(!m.backend->write_mic(&m.data, STUDIO_MIC, KEY_MIC_AUTO_GAIN, 1));
    assert(!m.backend->write_mic(&m.data, STUDIO_MIC, KEY_MIC_ECHO_CANCELLATION, 1));
    assert(!m.backend->write_mic(&m.data, STUDIO_MIC, KEY_MIC_NOISE_REDUCTION, 1));
    key(NAV_DOWN);
    key(NAV_UP);
    key(NAV_ENTER);
    assert(m.tile == MIC_GAIN && !settings_number(&m, KEY_MIC_AUTO_GAIN));
    key(NAV_LEFT);
    assert(settings_number(&m, KEY_MIC_GAIN) == 55);
    key(NAV_BACK);
    key(NAV_UP);
    key(NAV_RIGHT);
    assert(mic_current_input(&m) == STUDIO_MIC && mic_settings_device(&m) == HEADPHONES);
    assert(settings_number(&m, KEY_MIC_GAIN) == 60);
    bt->devices[HEADPHONES].connected = false;
    assert(!mic_set_gain(&m, 90)); /* never redirect a stale drag to the fallback */
    assert(settings_tick(&m, 1) && m.microphone.picking && m.microphone.focus == STUDIO_MIC);
    assert(settings_number(&m, KEY_MIC_GAIN) == 55 && bt->audio_output == SPEAKER);
    bt->devices[STUDIO_MIC].has_microphone = false;
    assert(settings_tick(&m, 1) && !m.microphone.count && mic_current_input(&m) == MIC_NONE);
    bt->devices[HEADSET].connected = true;
    assert(settings_tick(&m, 1) && m.microphone.count == 1 && mic_current_input(&m) == HEADSET);
    key(NAV_RIGHT);
    bt->enabled = false;
    assert(settings_tick(&m, 1) && !mic_in_detail(&m) && !m.microphone.count);
    settings_init(&m);
}

int main(void)
{
    check_filter();
    check_191();
    check_builtin();
    check_bluetooth_capture();
    return 0;
}
