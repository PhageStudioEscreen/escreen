/* Never replace a user's preferences with a syntactically valid but broken
 * template. Use an isolated package and data directory, not the checkout. */
#include "settings_model.h"
#include "pgs_paths.h"

#include <assert.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

static void put(const char * path, const char * text)
{
    FILE * file = fopen(path, "wb");
    assert(file && fputs(text, file) >= 0 && !fclose(file));
}

static void expect(const char * path, const char * expected)
{
    char * actual = read_text_file(path);
    assert(actual && !strcmp(actual, expected));
    free(actual);
}

int main(void)
{
    char cwd[PGS_PATH_MAX], tmp[] = "/tmp/pgs-system.XXXXXX";
    char * manifest = read_text_file("apps/setting/base/info.json");
    char * factory  = read_text_file("apps/setting/resources/defaults.json");
    assert(manifest && factory && getcwd(cwd, sizeof(cwd)) && mkdtemp(tmp) && !chdir(tmp));
    assert(!setenv("PGS_SHARE_DIR", ".", 1) && !setenv("PGS_DATA_DIR", "data", 1));
    assert(!mkdir("apps", 0700) && !mkdir("apps/setting", 0700) && !mkdir("apps/setting/base", 0700));
    assert(!mkdir("apps/setting/resources", 0700));
    put("apps/setting/base/info.json", manifest);
    put("apps/setting/resources/defaults.json", factory);
    free(manifest);
    assert(pgs_paths_init("setting"));
    const pgs_app_paths_t * paths = pgs_paths();
    const char * prefs            = "{\"sound\":{\"volume\":30},\"battery\":{\"saver\":true}}";
    assert(pgs_write_config(paths, prefs));
    put(paths->hardware, "{\"battery\":{\"type\":\"internal\"}}");
    assert(pgs_write_data("save.bin", "keep", 4));
    settings_data_t data               = {0};
    const settings_backend_t * backend = &settings_default_backend;
    backend->load(&data);
    int job = 0;
    assert(backend->system_action(&data, KEY_SYSTEM_RESTART, &job) == SYSTEM_PREVIEW);
    assert(backend->system_action(&data, KEY_SYSTEM_LOADER, &job) == SYSTEM_PREVIEW);
    assert(!job && data.values[KEY_SOUND_VOLUME].number == 30 && data.values[KEY_BATTERY_SAVER].number);
    const char * bad[] = {"{", "{\"display\":{},\"sound\":{}}",
                          "{\"display\":{\"brightness\":50,\"dim_brightness\":99},"
                          "\"sound\":{\"volume\":45,\"muted\":false,\"key_tones\":false,\"prompt_tones\":true}}"};
    for(size_t i = 0; i < sizeof(bad) / sizeof(bad[0]); i++) {
        put(paths->defaults, bad[i]);
        assert(backend->system_action(&data, KEY_SYSTEM_RESET, &job) == SYSTEM_FAILED);
        expect(paths->config, prefs);
        assert(data.values[KEY_SOUND_VOLUME].number == 30 && data.values[KEY_BATTERY_SAVER].number);
    }
    put(paths->defaults, factory);
    assert(backend->system_action(&data, KEY_SYSTEM_RESET, &job) == SYSTEM_DONE);
    assert(data.values[KEY_SOUND_VOLUME].number == 45 && !data.values[KEY_BATTERY_SAVER].number);
    expect(paths->config, factory);
    expect(paths->hardware, "{\"battery\":{\"type\":\"internal\"}}");
    expect("data/apps/setting/save.bin", "keep");
    free(factory);
    assert(!unlink(paths->config) && !unlink("data/apps/setting/save.bin"));
    assert(!rmdir(paths->data) && !rmdir("data/apps") && !rmdir("data"));
    assert(!unlink(paths->defaults) && !unlink(paths->hardware) && !unlink("apps/setting/base/info.json"));
    assert(!rmdir("apps/setting/base") && !rmdir("apps/setting/resources") && !rmdir("apps/setting") && !rmdir("apps"));
    assert(!chdir(cwd) && !rmdir(tmp));
    return 0;
}
