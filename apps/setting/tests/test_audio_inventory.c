#include "settings_model.h"

#include <assert.h>
#include <glib/gstdio.h>
#include <string.h>
#include <unistd.h>

static settings_model_t model;

static void add_pcm(const char * root, int card, const char * id, const char * pcm)
{
    g_autofree char * dir   = g_strdup_printf("%s/sys/class/sound/card%d", root, card);
    g_autofree char * file  = g_build_filename(dir, "id", NULL);
    g_autofree char * entry = g_build_filename(root, "sys/class/sound", pcm, NULL);
    g_autofree char * node  = g_build_filename(root, "dev/snd", pcm, NULL);
    assert(!g_mkdir_with_parents(dir, 0700));
    assert(g_file_set_contents(file, id, -1, NULL));
    assert(!g_mkdir(entry, 0700));
    /* A character node for stat only. Never touch the host audio subsystem. */
    assert(!symlink("/dev/null", node));
}

static void clean(const char * dir)
{
    GDir * listing = g_dir_open(dir, 0, NULL);
    assert(listing);
    const char * name;
    while((name = g_dir_read_name(listing))) {
        g_autofree char * path = g_build_filename(dir, name, NULL);
        if(g_file_test(path, G_FILE_TEST_IS_DIR))
            clean(path);
        else
            assert(!g_remove(path));
    }
    g_dir_close(listing);
    assert(!g_rmdir(dir));
}

static void open_page(settings_page_t page)
{
    for(int i = 0; i < HOME_COUNT; i++) {
        if(settings_home[i] != page) continue;
        assert(settings_select(&model, i) && settings_input(&model, NAV_ENTER) && model.page == page);
        return;
    }
    assert(false);
}

int main(void)
{
    g_autofree char * root = g_dir_make_tmp("setting-audio-XXXXXX", NULL);
    assert(root);
    settings_init(&model);
    audio_inventory_t * list = &model.data.audio;
    audio_read_inventory(list, root);
    assert(list->status == AUDIO_UNREADABLE);
    g_autofree char * dir   = g_build_filename(root, "sys/class/sound", NULL);
    g_autofree char * nodes = g_build_filename(root, "dev/snd", NULL);
    assert(!g_mkdir_with_parents(dir, 0700) && !g_mkdir_with_parents(nodes, 0700));
    audio_read_inventory(list, root);
    assert(list->status == AUDIO_READY && !list->count);
    open_page(PAGE_SOUND);
    assert(settings_select(&model, SOUND_OUTPUT) && settings_input(&model, NAV_ENTER));
    settings_audio_t * s = &model.sound;
    assert(s->picking && !s->count && !sound_output_available(&model, SOUND_LOCAL));
    assert(settings_input(&model, NAV_DOWN) && settings_input(&model, NAV_ENTER) && !s->pcm_detail);
    add_pcm(root, 4, "rockchipes8311\n", "pcmC4D0p");
    add_pcm(root, 4, "rockchipes8311\n", "pcmC4D0c");
    add_pcm(root, 0, "rk3506acodecmic\n", "pcmC0D0c");
    add_pcm(root, 1, "Loopback\n", "pcmC1D0p");
    audio_read_inventory(list, root);
    assert(list->count == 3 && !list->partial);
    audio_inventory_refresh(&model);
    assert(s->count == 1 && !strcmp(audio_inventory_summary(&model, false), "ES8311"));
    assert(settings_input(&model, NAV_ENTER) && s->pcm_detail && s->pcm.index == 4);
    add_pcm(root, 2, "External\n", "pcmC2D2p");
    audio_read_inventory(list, root);
    audio_inventory_refresh(&model);
    assert(s->focus == 1 && s->pcm_detail && s->pcm.index == 4);
    /* Swap the index without changing the card identity, then drop it. */
    list->items[s->ids[s->focus]].index = 5;
    audio_inventory_refresh(&model);
    assert(s->pcm_detail && s->pcm.index == 5);
    g_autofree char * unplug = g_build_filename(nodes, "pcmC4D0p", NULL);
    assert(!g_remove(unplug));
    audio_read_inventory(list, root);
    audio_inventory_refresh(&model);
    assert(list->partial && !s->pcm_detail && s->count == 1 && s->pcm.index == 2);
    assert(settings_input(&model, NAV_BACK) && !s->picking);
    assert(settings_input(&model, NAV_BACK) && model.page == PAGE_HOME);

    g_autofree char * policy = NULL;
    assert(g_file_get_contents("resources/config.json", &policy, NULL, NULL));
    assert(mic_filter_parse(&model.mic_filter, policy, MIC_MODEL_191));
    open_page(PAGE_MICROPHONE);
    s = &model.microphone;
    assert(!s->count);
    assert(mic_filter_parse(&model.mic_filter, policy, "PhageStudio EScreen 2.29"));
    audio_inventory_refresh(&model);
    assert(s->count == 1 && !strcmp(s->pcm.card, "rk3506acodecmic"));
    assert(settings_select(&model, 0) && settings_input(&model, NAV_ENTER) && s->pcm_detail);
    assert(!mic_filter_parse(&model.mic_filter, "{}", MIC_MODEL_191));
    audio_inventory_refresh(&model);
    assert(!s->pcm_detail && !s->count && !strcmp(audio_inventory_summary(&model, true), "输入规则不可用"));
    assert(settings_input(&model, NAV_BACK) && model.page == PAGE_HOME);
    for(int i = 0; i < 6; i++) {
        char pcm[32];
        snprintf(pcm, sizeof(pcm), "pcmC2D%dp", i + 3);
        add_pcm(root, 2, "External\n", pcm);
    }
    audio_read_inventory(list, root);
    open_page(PAGE_SOUND);
    assert(settings_select(&model, SOUND_OUTPUT) && settings_input(&model, NAV_ENTER));
    s = &model.sound;
    assert(s->count == 7 && settings_input(&model, NAV_UP) && s->top == 3 && s->pcm.device == 8);
    assert(settings_input(&model, NAV_DOWN) && !s->top && s->pcm.device == 2);
    assert(!settings_select(&model, s->count));
    clean(root);
    return 0;
}
