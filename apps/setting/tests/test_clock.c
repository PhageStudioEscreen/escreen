#include "settings_model.h"
#include "pgs_paths.h"
#include <pthread.h>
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

static clock_page_t * const c = &model.clock;
static pthread_t ui;
static gint reads, saves, hold;
static pgs_clock_snapshot_t actual;
static const char * response;
static const char * read_error;

static void settle(void)
{
    gint64 deadline = g_get_monotonic_time() + 3 * G_USEC_PER_SEC;
    while(c->job) {
        assert(g_get_monotonic_time() < deadline);
        settings_tick(&model, 0);
        g_usleep(500);
    }
    assert(c->operation == CLOCK_IDLE);
}

static void open_clock(void)
{
    while(model.home < HOME_COUNT && settings_home[model.home] != PAGE_MORE) model.home++;
    assert(model.home < HOME_COUNT);
    key(NAV_ENTER);
    assert(settings_select(&model, 1));
    key(NAV_ENTER);
    assert(model.page == PAGE_LANGUAGE && !c->detail && c->job);
    settle();
}

static void close_clock(void)
{
    if(c->detail || c->edit) key(NAV_BACK);
    key(NAV_BACK);
    assert(model.page == PAGE_MORE && model.tile == 1 && !c->job);
    key(NAV_BACK);
    assert(model.page == PAGE_HOME);
}

static const char * read_fake(pgs_clock_snapshot_t * out)
{
    assert(!pthread_equal(ui, pthread_self()));
    g_atomic_int_inc(&reads);
    while(g_atomic_int_get(&hold)) g_usleep(1000);
    if(read_error) {
        memset(out, 0xff, sizeof(*out)); /* An error reply is not a snapshot. */
        return read_error;
    }
    *out = actual;
    return "OK";
}

static const char * save_fake(const pgs_clock_snapshot_t * base, const char * id, bool hour_24,
                              pgs_clock_snapshot_t * out)
{
    assert(!pthread_equal(ui, pthread_self()));
    g_atomic_int_inc(&saves);
    if(response) {
        if(!strcmp(response, "Conflict")) {
            assert(base->revision == 5 && !strcmp(base->epoch, "old"));
            actual.revision = 6;
            actual.hour_24  = false;
            strcpy(actual.epoch, "new");
        }
        memset(out, 0xff, sizeof(*out));
        return response;
    }
    assert(base->revision == actual.revision && !strcmp(base->epoch, actual.epoch));
    actual.revision++;
    strcpy(actual.timezone, id);
    actual.hour_24 = hour_24;
    *out           = actual;
    return "OK";
}

static void faults(void)
{
    static const clock_backend_t fake = {read_fake, save_fake};
    settings_backend_t backend        = settings_default_backend;
    backend.clock                     = &fake;
    settings_init_with_backend(&model, &backend);
    actual = (pgs_clock_snapshot_t){
        .timezone = "Etc/UTC", .hour_24 = true, .writable = true, .applied = true, .revision = 5, .epoch = "old"};
    open_clock();
    assert(clock_effective(&model) == ZONE_UTC && !c->twelve);
    key(NAV_DOWN);
    key(NAV_DOWN);
    key(NAV_ENTER);
    assert(settings_select(&model, CLOCK_CHOICE + 1));
    response = "Conflict";
    key(NAV_ENTER);
    assert(!settings_select(&model, CLOCK_CHOICE));
    key(NAV_ENTER);
    settle();
    assert(reads == 2 && saves == 1 && c->base.revision == 6 && c->detail && c->zone == ZONE_TOKYO && c->twelve);
    assert(strstr(clock_notice(&model), "变化"));
    response = NULL;
    key(NAV_ENTER);
    settle();
    assert(saves == 2 && !c->detail && actual.revision == 7 && !actual.hour_24 &&
           !strcmp(actual.timezone, "Asia/Tokyo"));
    response = "CommitUncertain";
    key(NAV_DOWN);
    key(NAV_ENTER);
    settle();
    assert(reads == 3 && saves == 3 && c->edit == CLOCK_FORMAT && c->draft_hour_24 && c->twelve);
    assert(strstr(clock_notice(&model), "不一致"));
    actual.hour_24 = true;
    actual.revision++;
    key(NAV_ENTER);
    settle();
    assert(reads == 4 && saves == 4 && !c->edit && !c->twelve && c->base.revision == 8);
    response = "WriteFailed";
    key(NAV_ENTER);
    settle();
    assert(saves == 5 && c->known && c->edit == CLOCK_FORMAT && !c->draft_hour_24 && !c->twelve);
    assert(strstr(clock_notice(&model), "失败"));
    key(NAV_BACK);
    response       = NULL;
    actual.applied = false;
    key(NAV_UP);
    key(NAV_ENTER);
    key(NAV_UP);
    key(NAV_ENTER);
    settle();
    assert(saves == 6 && reads == 5 && c->detail && !c->base.applied && !c->notice_ms);
    assert(strstr(clock_notice(&model), "未生效") && clock_effective(&model) == ZONE_TOKYO);
    close_clock();
    actual.applied  = true;
    actual.writable = false;
    open_clock();
    assert(!clock_writable(&model) && strstr(clock_notice(&model), "只读"));
    key(NAV_UP);
    key(NAV_ENTER);
    settle();
    assert(saves == 6 && !c->twelve);
    close_clock();
    for(const char ** e = (const char *[]){"Offline", "Unsupported", "NotReady", "StorageError", "UnsupportedSchema",
                                           "AccessDenied", NULL};
        *e; e++) {
        read_error = *e;
        open_clock();
        assert(!c->known && !clock_writable(&model) && clock_notice(&model));
        assert(clock_effective(&model) == model.data.clock.local_zone);
        key(NAV_UP);
        key(NAV_ENTER);
        settle();
        assert(!c->known && saves == 6);
        close_clock();
    }
    read_error      = NULL;
    actual.writable = true;
    open_clock();
    response = "ZoneUnavailable";
    key(NAV_DOWN);
    key(NAV_DOWN);
    key(NAV_ENTER);
    key(NAV_DOWN);
    key(NAV_ENTER);
    settle();
    assert(c->detail && !c->known && strstr(clock_notice(&model), "时区数据"));
    key(NAV_SCAN);
    settle();
    assert(c->known && c->zone == ZONE_TOKYO && saves == 7);
    close_clock();

    /* Do not join a blocked read on navigation. */
    g_atomic_int_set(&hold, 1);
    key(NAV_ENTER);
    assert(settings_select(&model, 1));
    key(NAV_ENTER);
    assert(c->job);
    key(NAV_BACK);
    assert(!c->job && model.page == PAGE_MORE);
    g_atomic_int_set(&hold, 0);
    key(NAV_BACK);
    open_clock();
    assert(c->known && !c->edit && !c->detail);
    close_clock();
}

int main(void)
{
    ui         = pthread_self();
    char dir[] = "/tmp/setting-clock-data.XXXXXX";
    assert(mkdtemp(dir) && !setenv("PGS_DATA_DIR", dir, 1) && !setenv("PGS_SHARE_DIR", ".", 1));
    unsetenv("PGS_SIM_CLOCK");
    unsetenv("PGS_SIM_CLOCK_SAVE");
    assert(pgs_paths_init("setting"));
    settings_init(&model);
    clock_info_t observer;
    check_observer(&observer);
    assert(!strcmp(clock_language(&observer), "English"));
    assert(clock_zone_index("Asia/Shanghai") == ZONE_SHANGHAI && clock_zone_index("UTC") == ZONE_UNKNOWN);
    open_clock();
    assert(c->known && c->base.hour_24 && !c->twelve && clock_effective(&model) == ZONE_SHANGHAI);
    key(NAV_ENTER);
    assert(c->detail && !settings_select(&model, 1));
    key(NAV_BACK);
    key(NAV_DOWN);
    key(NAV_ENTER);
    assert(c->detail && model.tile == CLOCK_NETWORK);
    model.data.request_info = false;
    key(NAV_SCAN);
    assert(model.data.request_info);
    settle();
    key(NAV_BACK);
    key(NAV_DOWN);
    key(NAV_ENTER);
    assert(c->detail && c->zone == ZONE_SHANGHAI);
    key(NAV_DOWN);
    assert(c->zone == ZONE_TOKYO && clock_effective(&model) == ZONE_SHANGHAI);
    check_text(&model.data.clock, c->zone, c->instant, false, "2027-01-01  00:30:00");
    key(NAV_BACK);
    assert(!c->detail && !c->base.revision && clock_effective(&model) == ZONE_SHANGHAI);
    key(NAV_ENTER);
    assert(settings_select(&model, CLOCK_CHOICE + 1));
    key(NAV_ENTER);
    settle();
    assert(!c->detail && c->base.revision == 1 && clock_effective(&model) == ZONE_TOKYO);
    int64_t start = c->instant;
    settings_tick(&model, 990);
    assert(c->instant == start);
    assert(settings_tick(&model, 10) && c->instant == start + 1);
    char scratch[40];
    assert(!clock_text(&model.data.clock, ZONE_UNKNOWN, start, false, scratch));
    assert(!clock_text(&model.data.clock, ZONE_TOKYO, -1, false, scratch));
    model.data.clock.available[ZONE_SHANGHAI] = false;
    assert(!clock_text(&model.data.clock, ZONE_SHANGHAI, start, false, scratch));
    key(NAV_ENTER);
    key(NAV_UP);
    key(NAV_ENTER);
    assert(c->detail && !c->job && c->base.revision == 1 && c->notice);
    key(NAV_BACK);
    key(NAV_DOWN);
    key(NAV_ENTER);
    settle();
    assert(c->twelve && !c->base.hour_24 && c->base.revision == 2);
    close_clock();
    settings_init(&model);
    open_clock();
    assert(c->twelve && clock_effective(&model) == ZONE_TOKYO && c->base.revision == 2);
    key(NAV_UP);
    key(NAV_RIGHT);
    settle();
    assert(!c->twelve && c->base.revision == 3);
    close_clock();
    faults();
    char path[PGS_PATH_MAX];
    assert(pgs_data_file(path, "clock-sim.json") && !unlink(path));
    assert(!unlink(pgs_paths()->config) && !rmdir(pgs_paths()->data));
    assert(pgs_path_join(path, dir, "apps") && !rmdir(path) && !rmdir(dir));
    return 0;
}
