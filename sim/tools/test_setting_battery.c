/* Battery policy, independent readings and private preferences, without LVGL. */
#include "settings_model.h"
#include "core/battery_config.h"
#include "pgs_paths.h"

#include <assert.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

static settings_model_t m;

static void check_policy(void)
{
    const char * shared[] = {NULL,
                             "",
                             "{",
                             "{}",
                             "[]",
                             "{\"battery\":false}",
                             "{\"battery\":{\"type\":true}}",
                             "{\"battery\":{\"type\":\"INTERNAL\"}}",
                             "{\"battery\":{\"type\":\"internal\"}}x",
                             "{\"battery\":{\"type\":\"internal\"},\"battery\":{}}",
                             "{\"battery\":{\"type\":\"internal\",\"type\":\"shared\"}}",
                             "{\"battery\":{\"type\":\"internal\",\"models\":[\"board\"],\"models\":[]}}",
                             "{\"battery\":{\"type\":\"internal\",\"models\":[]}}",
                             "{\"battery\":{\"type\":\"internal\",\"models\":\"board\"}}",
                             "{\"battery\":{\"type\":\"internal\",\"models\":[\"board\",0]}}"};
    for(size_t i = 0; i < sizeof(shared) / sizeof(shared[0]); i++) assert(!battery_internal_config(shared[i], "board"));
    assert(battery_internal_config("{\"battery\":{\"type\":\"internal\"}}", NULL));
    const char * scoped = "{\"battery\":{\"type\":\"internal\",\"models\":[\"board A\",\"board B\"]}}";
    assert(battery_internal_config(scoped, "board B"));
    assert(!battery_internal_config(scoped, NULL));
    assert(!battery_internal_config(scoped, "board"));
    assert(!battery_internal_config(scoped, "board C"));
}

static void key(settings_key_t k)
{
    assert(settings_input(&m, k));
}

static void open_battery(bool internal)
{
    settings_init(&m);
    assert(!m.battery_internal);
    m.battery_internal = internal;
    int i              = 0;
    while(i < HOME_COUNT && settings_home[i] != PAGE_BATTERY) i++;
    assert(settings_select(&m, i));
    key(NAV_ENTER);
    assert(m.page == PAGE_BATTERY);
}

static void check_shared(void)
{
    open_battery(false);
    char text[SETTINGS_SUMMARY_SIZE];
    assert(m.tile == BATTERY_READ_ONLY && battery_level(&m) == 80);
    assert(!strcmp(settings_value(&m, BATTERY_LEVEL, text), "约 80%"));
    for(int row = 0; row < TILE_COUNT; row++) assert(!settings_select(&m, row));
    assert(!battery_set_warning(&m, 0));
    key(NAV_DOWN);
    key(NAV_RIGHT);
    key(NAV_ENTER);
    assert(m.page == PAGE_BATTERY && m.tile == BATTERY_READ_ONLY && !m.write_failed);
    assert(!settings_number(&m, KEY_BATTERY_SAVER) && settings_number(&m, KEY_BATTERY_WARNING) == 2);
    m.data.values[KEY_BATTERY_LEVEL].number = 100;
    assert(!strcmp(settings_summary(&m, text), "共享 · 90% 以上 · 充电中"));
    m.data.values[KEY_BATTERY_CHARGING].number = CHARGE_IDLE;
    m.data.values[KEY_BATTERY_LEVEL].number    = 6;
    assert(!strcmp(settings_value(&m, BATTERY_LEVEL, text), "不足 10%") && !battery_warning_active(&m));
    m.data.values[KEY_BATTERY_LEVEL].number = 0;
    assert(battery_level(&m) == 0);
    m.data.values[KEY_BATTERY_LEVEL].number = 101;
    assert(battery_level(&m) < 0 && !strcmp(settings_value(&m, BATTERY_CHARGING, text), "未充电"));
    m.data.values[KEY_BATTERY_LEVEL].number    = 12;
    m.data.battery.level_reported              = false;
    m.data.values[KEY_BATTERY_CHARGING].number = CHARGE_UNKNOWN;
    assert(!strcmp(settings_summary(&m, text), "共享 · 暂无数据 · 状态未知"));
    key(NAV_BACK);
    assert(m.page == PAGE_HOME && settings_home[m.home] == PAGE_BATTERY);
}

static void check_internal(const pgs_app_paths_t * paths)
{
    /* An older config lacks the new keys; the first write must preserve other preferences. */
    assert(pgs_write_config(paths, "{\"sound\":{\"volume\":35},\"extra\":true}"));
    open_battery(true);
    assert(m.tile == BATTERY_WARNING && battery_level(&m) == 78);
    assert(!settings_select(&m, BATTERY_LEVEL) && !settings_select(&m, BATTERY_CHARGING));
    assert(!battery_set_warning(&m, -1) && !battery_set_warning(&m, 4));
    m.data.values[KEY_BATTERY_LEVEL].number = 20;
    assert(!battery_warning_active(&m)); /* charging */
    m.data.values[KEY_BATTERY_CHARGING].number = CHARGE_IDLE;
    assert(battery_warning_active(&m));
    key(NAV_LEFT);
    assert(!m.write_failed && !battery_warning_active(&m) && settings_number(&m, KEY_BATTERY_WARNING) == 1);
    m.data.values[KEY_BATTERY_LEVEL].number = 0;
    assert(battery_warning_active(&m));
    key(NAV_LEFT);
    key(NAV_LEFT);
    assert(!battery_warning_active(&m) && !settings_number(&m, KEY_BATTERY_WARNING));
    key(NAV_ENTER);
    assert(battery_warning_active(&m));
    m.data.battery.level_reported = false;
    assert(!battery_warning_active(&m));
    key(NAV_DOWN);
    assert(m.tile == BATTERY_SAVER);
    key(NAV_ENTER);
    assert(!m.write_failed && settings_number(&m, KEY_BATTERY_SAVER));
    key(NAV_BACK);
    assert(m.page == PAGE_HOME && !battery_set_warning(&m, 2));
    open_battery(true);
    assert(settings_number(&m, KEY_BATTERY_WARNING) == 1 && settings_number(&m, KEY_BATTERY_SAVER));
    assert(settings_number(&m, KEY_SOUND_VOLUME) == 35);
    char * saved = pgs_read_config(paths);
    assert(saved && strstr(saved, "\"extra\":true") && strstr(saved, "\"warning_percent\":10"));
    free(saved);
    assert(battery_set_warning(&m, 3));
    key(NAV_RIGHT);
    assert(settings_number(&m, KEY_BATTERY_WARNING) == 3);
    assert(pgs_write_config(paths, "{"));
    key(NAV_LEFT);
    assert(m.write_failed && settings_number(&m, KEY_BATTERY_WARNING) == 3);
    saved = pgs_read_config(paths);
    assert(saved && !strcmp(saved, "{"));
    free(saved);
}

int main(void)
{
    check_policy();
    char data[] = "/tmp/pgs-battery.XXXXXX";
    assert(mkdtemp(data) && !setenv("PGS_DATA_DIR", data, 1) && !setenv("PGS_SHARE_DIR", ".", 1));
    assert(!setenv("PGS_CATALOG_DIR", "nonexistent-share", 1) && !unsetenv("PGS_PKG_ROOT"));
    assert(pgs_paths_init("setting"));
    const pgs_app_paths_t * paths = pgs_paths();
    char * board                  = read_text_file(paths->hardware);
    assert(board && !battery_internal_config(board, MIC_MODEL_191));
    assert(pgs_write_config(paths, "{\"battery\":{\"type\":\"internal\",\"warning_percent\":15,\"saver\":1}}"));
    check_shared();
    check_internal(paths);
    char * after = read_text_file(paths->hardware);
    assert(after && !strcmp(after, board));
    free(after);
    free(board);
    char parent[PGS_PATH_MAX];
    assert(!unlink(paths->config) && !rmdir(paths->data));
    assert(pgs_path_join(parent, data, "apps") && !rmdir(parent) && !rmdir(data));
    return 0;
}
