/* Real package manifests, isolated user data. Updates and removals stay simulated. */
#include "settings_model.h"
#include "pgs_paths.h"

#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

static settings_model_t m;
static settings_apps_t * const s = &m.apps;
static unsigned commits;
static bool reject;

static void check_settings_profile(void)
{
    assert(pgs_paths_init("setting"));
    const pgs_app_paths_t * app = pgs_paths();
    char * board                = read_text_file(app->hardware);
    assert(board && strstr(board, "rk3506-acodec-mic"));
    assert(pgs_write_config(app, "{\"display\":{\"brightness\":80,\"dim_brightness\":32},"
                                 "\"sound\":{\"volume\":25,\"muted\":true}}"));
    assert(pgs_paths_init("setting"));
    settings_init(&m);
    assert(settings_number(&m, KEY_DISPLAY_BRIGHTNESS) == 80 && settings_number(&m, KEY_DISPLAY_DIM_LEVEL) == 32);
    assert(settings_number(&m, KEY_SOUND_VOLUME) == 25 && settings_number(&m, KEY_SOUND_MUTE));
    assert(pgs_clear_config(app) && access(app->config, F_OK));
    assert(pgs_paths_init("setting"));
    settings_init(&m);
    assert(settings_number(&m, KEY_DISPLAY_BRIGHTNESS) == 65 && settings_number(&m, KEY_DISPLAY_DIM_LEVEL) == 20);
    assert(settings_number(&m, KEY_SOUND_VOLUME) == 45 && !settings_number(&m, KEY_SOUND_MUTE));
    char * after = read_text_file(app->hardware);
    assert(after && !strcmp(board, after));
    free(after);
    free(board);
    assert(pgs_clear_config(app) && !rmdir(app->data));
}

static uint64_t blocks(const char * path)
{
    struct stat st;
    assert(!lstat(path, &st));
    return (uint64_t)st.st_blocks;
}

static void check_storage(void)
{
    const pgs_app_paths_t * p = pgs_paths();
    char nested[PGS_PATH_MAX], sparse[PGS_PATH_MAX], alias[PGS_PATH_MAX], external[PGS_PATH_MAX];
    assert(!pgs_data_file(alias, "../menu/config.json"));
    assert(!pgs_data_file(alias, "/etc/config.json"));
    assert(pgs_path_join(nested, p->data, "saves"));
    assert(pgs_data_file(sparse, "saves/sparse"));
    FILE * file = fopen(sparse, "wb");
    assert(file && !fseek(file, 16 * 1024 * 1024, SEEK_SET) && fputc('x', file) == 'x' && !fclose(file));
    assert(pgs_data_file(alias, "alias") && !link(sparse, alias));
    assert(pgs_data_file(external, "outside") && !symlink("..", external));
    assert(!pgs_data_file(alias, "outside/config.json")); /* No writes through a linked directory. */
    assert(pgs_path_join(alias, p->data, "alias"));
    app_record_t * entry = &s->catalog.items[s->selected];
    assert(!strcmp(entry->config_path, p->config));
    m.backend->apps->measure(entry);
    uint64_t expected = blocks(p->data) + blocks(p->config) + blocks(nested) + blocks(sparse) + blocks(external);
    assert(!entry->data_unknown && entry->data_kib == (expected + 1) / 2);
    assert(!unlink(external) && !unlink(alias) && !unlink(sparse) && !rmdir(nested));
    assert(pgs_write_data("save.bin", "keep", 4));
    m.backend->apps->measure(entry);
}

static bool apply(app_record_t * app, app_action_t action)
{
    commits++;
    return !reject && settings_default_backend.apps->apply(app, action);
}

static void key(settings_key_t k)
{
    assert(settings_input(&m, k));
}

static void click(int id)
{
    assert(settings_select(&m, id));
    key(NAV_ENTER);
}

static void open_apps(void)
{
    assert(m.page == PAGE_HOME);
    int i = 0;
    while(i < HOME_COUNT && settings_home[i] != PAGE_APPS) i++;
    click(i);
    assert(m.page == PAGE_APPS && s->screen == APPS_HOME);
    click(HOME_AVAILABLE);
    assert(s->screen == APPS_LIST && s->browsing_new && !apps_list_count(s));
    key(NAV_BACK);
    click(HOME_INSTALLED);
    assert(s->screen == APPS_LIST && !s->browsing_new);
}

static int slot(const char * id)
{
    for(int i = 0; i < s->catalog.count; i++)
        if(!strcmp(s->catalog.items[i].id, id)) return i;
    assert(false);
    return -1;
}

static void confirm(app_action_t action)
{
    assert(s->screen == APPS_DETAIL);
    click(action);
    assert(s->screen == APPS_CONFIRM && s->action == action && s->confirm == APP_CANCEL);
    assert(!settings_select(&m, APP_UNINSTALL) && !settings_select(&m, APP_ROW_BASE));
}

static void start(app_action_t action)
{
    confirm(action);
    click(APP_PROCEED);
    assert(s->screen == APPS_RUNNING && !s->stage && !s->elapsed_ms);
    assert(!settings_select(&m, APP_PROCEED) && !settings_select(&m, APP_ROW_BASE));
}

static void check_catalog(void)
{
    assert(apps_load(&m, "."));
    open_apps();
    assert(s->count == s->catalog.count && s->count > APPS_VISIBLE && s->updates);
    char text[SETTINGS_SUMMARY_SIZE], expected[SETTINGS_SUMMARY_SIZE];
    snprintf(expected, sizeof(expected), "%d 个应用 · %d 个可更新", s->count, s->updates);
    assert(!strcmp(settings_summary(&m, text), expected));
    for(int i = 1; i < s->count; i++) {
        const app_record_t *a = &s->catalog.items[i - 1], *b = &s->catalog.items[i];
        assert(a->order < b->order || (a->order == b->order && strcmp(a->id, b->id) < 0));
    }
    assert(s->selected == 0 && !s->top);
    assert(!settings_select(&m, APP_UPDATE) && !settings_select(&m, APP_ROW_BASE + s->count));
    s->selected = -1; /* A refresh removed the current selection. */
    key(NAV_ENTER);
    assert(s->screen == APPS_LIST && s->selected == 0 && !commits);
    s->selected = s->catalog.count;
    apps_scroll(s, 1);
    assert(s->screen == APPS_LIST && s->selected == 0 && !s->top);
    key(NAV_UP);
    assert(s->selected == s->count - 1 && s->top == s->count - APPS_VISIBLE);
    key(NAV_DOWN);
    assert(!s->selected && !s->top);
    apps_scroll(s, 100);
    assert(s->selected == s->top && s->top == s->count - APPS_VISIBLE);
    apps_scroll(s, -100);
    assert(!s->selected && !s->top);

    click(APP_ROW_BASE + slot("helloworld"));
    const app_record_t * app = apps_selected(s);
    assert(s->screen == APPS_DETAIL && !strcmp(app->name, "你好世界"));
    assert(strstr(app->icon_path, "/apps/helloworld/base/icon.png"));
    assert(app->version[0] && app->update_version && app->size_kib && app->data_kib);
    assert(!settings_select(&m, APP_ROW_BASE + slot("setting")));
    apps_scroll(s, 1);
    assert(apps_selected(s) == app);
}

static void check_cancellation(void)
{
    const app_record_t * app = apps_selected(s);
    for(int i = 0; i < APP_ACTION_COUNT; i++) {
        if(i == APP_ROLLBACK) {
            assert(!settings_select(&m, i)); /* No previous version yet. */
            continue;
        }
        confirm(i);
        key(NAV_ENTER); /* The default button is cancel, even after a previous approval. */
        assert(s->screen == APPS_DETAIL);
        confirm(i);
        key(NAV_RIGHT);
        assert(s->confirm == APP_PROCEED);
        key(NAV_BACK);
        start(i);
        key(NAV_ENTER);
        key(NAV_DOWN);
        settings_tick(&m, 1300);
        assert(s->screen == APPS_RUNNING && s->action == (app_action_t)i);
        key(NAV_BACK);
        settings_tick(&m, 60000);
        assert(s->screen == APPS_DETAIL && apps_selected(s) == app && !commits);
        assert(!access(pgs_paths()->config, F_OK));
    }
}

static void check_update_and_clear(void)
{
    const app_record_t * app = apps_selected(s);
    int updates = s->updates, count = s->count;
    uint64_t size = app->size_kib, data = app->data_kib;
    char version[64];
    snprintf(version, sizeof(version), "%s", app->update_version);
    confirm(APP_UPDATE);
    key(NAV_RIGHT);
    key(NAV_ENTER);
    assert(settings_tick(&m, 1600) && s->stage == 1);
    assert(settings_tick(&m, 1999) && s->stage == 2 && !commits);
    assert(app->size_kib == size && s->updates == updates);
    assert(settings_tick(&m, 1) && s->screen == APPS_DONE && commits == 1);
    assert(!strcmp(app->version, version) && !app->update_version && app->size_kib == size);
    assert(app->data_kib == data && s->updates == updates - 1 && s->count == count);
    assert(settings_tick(&m, 1500) && s->screen == APPS_DETAIL && commits == 1);
    assert(!settings_select(&m, APP_UPDATE));
    assert(s->action == APP_ROLLBACK && !strcmp(app->rollback_version, "0.1.0"));
    confirm(APP_ROLLBACK);
    assert(!settings_select(&m, APP_DOWNLOAD_ONLY));
    key(NAV_ENTER);
    assert(s->screen == APPS_DETAIL && !strcmp(app->version, version) && commits == 1);
    key(NAV_LEFT);
    assert(s->action == APP_CLEAR_DATA);

    size   = app->size_kib;
    reject = true;
    start(APP_CLEAR_DATA);
    assert(settings_tick(&m, 60000) && m.write_failed && commits == 2);
    assert(s->screen == APPS_DETAIL && app->data_kib == data);
    assert(!access(pgs_paths()->config, F_OK));
    reject = false;
    start(APP_CLEAR_DATA);
    assert(settings_tick(&m, 60000) && s->screen == APPS_DONE && !m.write_failed && commits == 3);
    char save[PGS_PATH_MAX];
    assert(pgs_path_join(save, pgs_paths()->data, "save.bin"));
    assert(access(pgs_paths()->config, F_OK) && !app->can_clear_config);
    assert(app->data_kib == (blocks(pgs_paths()->data) + blocks(save) + 1) / 2);
    assert(app->size_kib == size && !strcmp(app->version, version));
    key(NAV_ENTER);
    assert(!settings_select(&m, APP_CLEAR_DATA) && s->action == APP_ROLLBACK);
    key(NAV_BACK);
    key(NAV_BACK);
    key(NAV_BACK);
    open_apps();
    assert(apps_selected(s) == app && !app->update_version);
    key(NAV_ENTER);
    assert(!settings_select(&m, APP_CLEAR_DATA) && app->data_kib);
    data = app->data_kib;
    start(APP_ROLLBACK);
    assert(settings_tick(&m, 60000) && s->screen == APPS_DONE && commits == 4);
    assert(!strcmp(app->version, "0.1.0") && !*app->rollback_version);
    assert(app->update_version && !strcmp(app->update_version, version) && s->updates == updates);
    assert(app->data_kib == data && s->count == count && !app->can_clear_config);
    key(NAV_ENTER);
    assert(s->screen == APPS_DETAIL && !settings_select(&m, APP_ROLLBACK) && s->action == APP_UPDATE);
    key(NAV_BACK);
}

static void uninstall_selected(void)
{
    const app_record_t * app = apps_selected(s);
    int removed = s->selected, count = s->count, updates = s->updates - (app->update_version != NULL);
    unsigned before = commits;
    key(NAV_RIGHT);
    assert(!app->size_unknown && !app->data_unknown && app->size_kib);
    uint64_t total = app->size_kib + app->data_kib;
    start(APP_UNINSTALL);
    assert(settings_tick(&m, 1200) && s->stage == 1 && !app->removed);
    assert(settings_tick(&m, 900) && s->screen == APPS_DONE && app->removed);
    assert(apps_selected(s) == app && s->released_kib == total && commits == before + 1);
    key(NAV_BACK);
    assert(s->screen == APPS_LIST && s->count == count - 1 && s->updates == updates);
    assert(!settings_select(&m, APP_ROW_BASE + removed));
}

static void check_uninstall(void)
{
    int removed = s->selected;
    uninstall_selected();
    assert(s->selected == removed + 1);
    key(NAV_UP);
    assert(s->selected == removed - 1);
    apps_scroll(s, 1);
    assert(s->selected == removed + 1);
    apps_scroll(s, -1);
    assert(s->selected == removed - 1);
    assert(settings_select(&m, APP_ROW_BASE + s->catalog.count - 1));
    uninstall_selected();
    assert(s->selected == s->catalog.count - 2 && s->top == s->count - APPS_VISIBLE);
    for(int i = 0; i < s->catalog.count; i++) {
        if(!s->catalog.items[i].update_version) continue;
        assert(settings_select(&m, APP_ROW_BASE + i));
        uninstall_selected();
    }
    assert(!s->updates && s->count);
    char text[SETTINGS_SUMMARY_SIZE], expected[SETTINGS_SUMMARY_SIZE];
    snprintf(expected, sizeof(expected), "%d 个应用", s->count);
    assert(!strcmp(settings_summary(&m, text), expected));
    while(s->count) {
        assert(apps_selected(s) && !apps_selected(s)->removed);
        uninstall_selected();
    }
    assert(!apps_selected(s) && !s->updates && !s->top);
    assert(!strcmp(settings_summary(&m, text), "暂无应用"));
    key(NAV_ENTER);
    assert(s->screen == APPS_LIST);
    key(NAV_BACK);
    key(NAV_BACK);
}

int main(void)
{
    char data[PGS_PATH_MAX];
    int len = snprintf(data, sizeof(data), "%s/pgs-data.XXXXXX", getenv("TMPDIR") ?: "/tmp");
    assert(len > 0 && (size_t)len < sizeof(data) && mkdtemp(data));
    assert(!setenv("PGS_DATA_DIR", data, 1) && !setenv("PGS_SHARE_DIR", ".", 1));
    check_settings_profile();
    assert(pgs_paths_init("helloworld"));
    char * original = read_text_file(pgs_paths()->defaults);
    char * initial  = pgs_read_config(pgs_paths());
    assert(original && initial && !strcmp(original, initial));
    free(initial);
    assert(pgs_write_config(pgs_paths(), "{\"test\":true}"));
    assert(pgs_paths_init("helloworld")); /* An upgrade/restart must not overwrite user choices. */
    char * custom = pgs_read_config(pgs_paths());
    assert(custom && !strcmp(custom, "{\"test\":true}"));
    free(custom);
    settings_backend_t backend = settings_default_backend;
    apps_backend_t apps        = *backend.apps;
    apps.apply                 = apply;
    backend.apps               = &apps;
    settings_init_with_backend(&m, &backend);
    check_catalog();
    check_storage();
    check_cancellation();
    check_update_and_clear();
    check_uninstall();
    assert(apps_load(&m, ".")); /* Simulated changes never touch installed files. */
    app_record_t * app = &s->catalog.items[slot("helloworld")];
    apps.measure(app);
    assert(app->update_version && app->data_kib && !app->removed && !app->can_clear_config);
    assert(access(pgs_paths()->config, F_OK)); /* Listing or measuring must not seed a config. */
    char * factory = read_text_file(pgs_paths()->defaults);
    assert(factory && !strcmp(original, factory));
    assert(pgs_paths_init("helloworld")); /* Only the next launch restores a fresh copy. */
    char * content = pgs_read_config(pgs_paths());
    assert(content && !strcmp(content, original));
    free(content);
    free(factory);
    free(original);
    char * saved = pgs_read_data("save.bin");
    assert(saved && !strcmp(saved, "keep"));
    free(saved);
    char save[PGS_PATH_MAX];
    assert(pgs_data_file(save, "save.bin") && !unlink(save));
    assert(!unlink(pgs_paths()->config) && !rmdir(pgs_paths()->data));
    char parent[PGS_PATH_MAX];
    assert(pgs_path_join(parent, data, "apps") && !rmdir(parent) && !rmdir(data));
    apps.measure(app);
    assert(!app->data_kib && !app->data_unknown);
    assert(!apps_load(&m, "nonexistent-share") && s->load_failed && !s->count && !apps_selected(s));
    open_apps();
    key(NAV_BACK);
    apps_release(&m);
    backend.apps = NULL;
    assert(!apps_load(&m, ".") && !apps_action_enabled(&m, APP_UNINSTALL));
    apps_release(&m);
    return 0;
}
