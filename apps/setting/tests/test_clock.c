#include "settings_model.h"
#include <assert.h>
#include <glib/gstdio.h>
#include <string.h>
#include <unistd.h>

static settings_model_t model;

static void check_text(const clock_info_t * info, unsigned zone, int64_t at, bool twelve, const char * expected)
{
    char text[40];
    assert(clock_text(info, zone, at, twelve, text) && !strcmp(text, expected));
}

static void check_observer(clock_info_t * info)
{
    g_autofree char * root = g_dir_make_tmp("setting-clock-XXXXXX", NULL);
    assert(root);
    const char * dirs[] = {"etc",
                           "var",
                           "var/run",
                           "proc",
                           "proc/53",
                           "sys",
                           "sys/class",
                           "sys/class/rtc",
                           "usr",
                           "usr/share",
                           "usr/share/zoneinfo",
                           "usr/share/zoneinfo/Etc",
                           "usr/share/zoneinfo/Asia"};
    for(unsigned i = 0; i < G_N_ELEMENTS(dirs); i++) {
        g_autofree char * dir = g_build_filename(root, dirs[i], NULL);
        assert(!g_mkdir(dir, 0700));
    }
    int64_t at = 1798731000;
    clock_observe(info, root, "{}", at);
    assert(info->local_zone == ZONE_UNKNOWN && info->desktop == LANGUAGE_UNKNOWN && info->rtc == OBS_NO &&
           info->ntpd == OBS_NO);
    for(unsigned i = 0; i < ZONE_COUNT; i++) {
        g_autofree char * src  = g_build_filename("/usr/share/zoneinfo", clock_zone_id(i), NULL);
        g_autofree char * dest = g_build_filename(root, src, NULL);
        assert(!symlink(src, dest));
    }
    g_autofree char * local = g_build_filename(root, "etc/localtime", NULL);
    g_autofree char * pid   = g_build_filename(root, "var/run/ntpd.pid", NULL);
    g_autofree char * comm  = g_build_filename(root, "proc/53/comm", NULL);
    g_autofree char * rtc   = g_build_filename(root, "sys/class/rtc/rtc1", NULL);
    assert(!symlink("../usr/share/zoneinfo/Etc/UTC", local));
    assert(g_file_set_contents(pid, "53\n", -1, NULL) && g_file_set_contents(comm, "ntpd\n", -1, NULL));
    assert(!g_mkdir(rtc, 0700));
    clock_observe(info, root, "{\"language\":\"zh-cn\",\"current\":\"keyboard\"}", at);
    assert(info->local_zone == ZONE_UTC && info->desktop == LANGUAGE_ZH && info->ntpd == OBS_YES &&
           info->rtc == OBS_YES);
    assert(info->kernel_sync == OBS_UNKNOWN);
    check_text(info, ZONE_UTC, at, false, "2026-12-31  15:30:00");
    check_text(info, ZONE_SHANGHAI, at, false, "2026-12-31  23:30:00");
    check_text(info, ZONE_TOKYO, at, true, "2027-01-01  12:30:00 AM");
    check_text(info, ZONE_UTC, at - 55800, true, "2026-12-31  12:00:00 AM");
    check_text(info, ZONE_UTC, at - 12600, true, "2026-12-31  12:00:00 PM");
    assert(g_file_set_contents(comm, "other\n", -1, NULL));
    assert(!g_remove(local) && !symlink("../usr/share/zoneinfo/Asia/Tokyo", local));
    clock_observe(info, root, "{\"language\":\"zz\"}", at);
    assert(info->desktop == LANGUAGE_UNKNOWN && info->ntpd == OBS_NO && info->local_zone == ZONE_TOKYO);
    assert(g_file_set_contents(pid, "not-a-pid", -1, NULL));
    clock_observe(info, root, "{\"language\":\"en\"}", at);
    assert(info->desktop == LANGUAGE_EN && info->ntpd == OBS_UNKNOWN);
    assert(!g_remove(pid) && !g_remove(comm) && !g_remove(local) && !g_rmdir(rtc));
    for(unsigned i = 0; i < ZONE_COUNT; i++) {
        g_autofree char * src = g_build_filename(root, "usr/share/zoneinfo", clock_zone_id(i), NULL);
        assert(!g_remove(src));
    }
    for(unsigned i = G_N_ELEMENTS(dirs); i > 0; i--) {
        g_autofree char * dir = g_build_filename(root, dirs[i - 1], NULL);
        assert(!g_rmdir(dir));
    }
    assert(!g_rmdir(root));
}

static void key(settings_key_t k)
{
    assert(settings_input(&model, k));
}

int main(void)
{
    settings_init(&model);
    check_observer(&model.data.clock);
    while(model.home < HOME_COUNT && settings_home[model.home] != PAGE_MORE) model.home++;
    assert(model.home < HOME_COUNT);
    key(NAV_ENTER);
    assert(settings_select(&model, 1));
    char scratch[40];
    assert(!strcmp(settings_value(&model, 1, scratch), "English"));
    key(NAV_ENTER);
    assert(model.page == PAGE_LANGUAGE && !model.clock.detail && !model.clock.twelve);
    key(NAV_ENTER);
    assert(model.clock.detail && !settings_select(&model, 1));
    key(NAV_BACK);
    key(NAV_DOWN);
    key(NAV_ENTER);
    assert(model.clock.detail && model.tile == CLOCK_NETWORK);
    model.data.request_info = false;
    key(NAV_SCAN);
    assert(model.data.request_info);
    key(NAV_BACK);
    key(NAV_DOWN);
    key(NAV_ENTER);
    key(NAV_ENTER);
    assert(model.clock.twelve && model.clock.detail && model.tile == CLOCK_ZONE);
    int64_t start = model.clock.instant;
    settings_tick(&model, 990);
    assert(model.clock.instant == start);
    assert(settings_tick(&model, 10) && model.clock.instant == start + 1);
    assert(!clock_text(&model.data.clock, ZONE_UNKNOWN, start, false, scratch));
    assert(!clock_text(&model.data.clock, ZONE_TOKYO, -1, false, scratch));
    model.data.clock.available[ZONE_TOKYO] = false;
    assert(!clock_text(&model.data.clock, ZONE_TOKYO, start, false, scratch));
    key(NAV_BACK);
    key(NAV_DOWN);
    key(NAV_ENTER);
    assert(!model.clock.twelve && model.tile == CLOCK_FORMAT);
    key(NAV_ENTER);
    key(NAV_BACK);
    assert(model.page == PAGE_MORE && model.tile == 1);
    key(NAV_ENTER);
    assert(!model.clock.twelve && !model.clock.detail && !model.tile);
    return 0;
}
