/* Real private configuration lifecycle, without LVGL or a device. Only
 * the temporary fixture is modified, never the packaged source defaults. */
#include "pgs_paths.h"

#include <assert.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <unistd.h>

static void put(const char * path, const char * text)
{
    FILE * file = fopen(path, "wb");
    assert(file && fputs(text, file) >= 0 && !fclose(file));
}

static void expect_text(const char * path, const char * expected)
{
    char * actual = read_text_file(path);
    assert(actual && !strcmp(actual, expected));
    free(actual);
}

static void check_selection(const char * id, const char * reference)
{
    char expected[PGS_PATH_MAX], file[PGS_PATH_MAX];
    assert(pgs_paths_init(id));
    const pgs_app_paths_t * app = pgs_paths();
    assert(pgs_path_join(expected, app->dir, reference));
    assert(!strcmp(pgs_load_selection(file), expected));
    char * selection = pgs_read_config(app);
    assert(selection && !strncmp(selection, "app:", 4) && strlen(selection) < 128);
    free(selection);
    assert(pgs_write_config(app, "data:removed-resource"));
    assert(!strcmp(pgs_load_selection(file), expected));
    assert(pgs_clear_config(app) && !pgs_can_clear_config(app));
    assert(access(app->config, F_OK) && !access(expected, R_OK));
    assert(!rmdir(app->data));
}

static void check_recovery(void)
{
    assert(!mkdir("packages", 0700) && !mkdir("packages/apps", 0700));
    assert(!mkdir("packages/apps/demo", 0700) && !mkdir("packages/apps/demo/base", 0700));
    assert(!mkdir("packages/apps/demo/resources", 0700));
    assert(!setenv("PGS_SHARE_DIR", "packages", 1) && !setenv("PGS_DATA_DIR", "user", 1));
    const char * manifest = "packages/apps/demo/base/info.json";
    const char * factory  = "packages/apps/demo/resources/defaults.json";
    put(manifest, "{\"package\":\"com.pgsapp.demo.service\","
                  "\"dependencies\":{\"pgs_core\":{\"version\":\"0.1.0\"}},"
                  "\"paths\":{\"executable\":\"pgs_demo\",\"config\":\"prefs/settings.json\","
                  "\"defaults\":\"resources/defaults.json\"}}");
    put(factory, "{\"volume\":10}");
    pgs_app_paths_t paths;
    cJSON * meta = pgs_load_manifest(&paths, "packages", "demo");
    assert(meta && !strcmp(paths.config, "user/apps/demo/prefs/settings.json"));
    cJSON_Delete(meta);
    assert(access("user", F_OK)); /* discovery has no side effects */
    assert(!pgs_load_manifest(&paths, "packages", "../demo"));

    const char * versions[] = {"0.1.1-dev", "0.1.1-dev-dev", "0.1.1-release", "0.1.1-dev/slot", "0.1.1"};
    for(size_t i = 0; i < sizeof(versions) / sizeof(*versions); ++i) {
        char content[512];
        snprintf(content, sizeof(content),
                 "{\"package\":\"com.pgsapp.demo.service\","
                 "\"dependencies\":{\"pgs_core\":{\"version\":\"%s\"}},"
                 "\"paths\":{\"executable\":\"pgs_demo\",\"config\":\"prefs/settings.json\","
                 "\"defaults\":\"resources/defaults.json\"}}",
                 versions[i]);
        put(manifest, content);
        meta = pgs_load_manifest(&paths, "packages", "demo");
        assert(meta && paths.runtime_available == (i == 0 || i == 4));
        cJSON_Delete(meta);
    }

    pid_t child = fork();
    assert(child >= 0);
    if(!child) _exit(pgs_paths_init("demo") ? 0 : 1);
    assert(pgs_paths_init("demo"));
    int status;
    assert(waitpid(child, &status, 0) == child && WIFEXITED(status) && !WEXITSTATUS(status));
    const pgs_app_paths_t * app = pgs_paths();
    expect_text(app->config, "{\"volume\":10}");
    assert(pgs_write_config(app, "{\"volume\":55}"));
    expect_text(factory, "{\"volume\":10}");
    assert(!rename(factory, "saved-template"));
    assert(!pgs_clear_config(app)); /* no safe recovery source */
    put(factory, "{broken");
    assert(!pgs_can_clear_config(app) && !pgs_clear_config(app));
    expect_text(app->config, "{\"volume\":55}");
    put(factory, "{\"volume\":20}");
    assert(pgs_paths_init("demo"));
    expect_text(app->config, "{\"volume\":55}"); /* upgrading the factory is not a reset */
    assert(pgs_clear_config(app) && access(app->config, F_OK));
    assert(pgs_paths_init("demo"));
    expect_text(app->config, "{\"volume\":20}");

    assert(!unlink(app->config));
    assert(!link(factory, app->config));
    assert(!pgs_clear_config(app) && !pgs_write_config(app, "bad"));
    assert(!unlink(app->config) && !symlink("saved-template", app->config));
    assert(!pgs_clear_config(app) && !pgs_write_config(app, "bad"));
    assert(!unlink(app->config));
    assert(!rmdir("user/apps/demo/prefs"));
    assert(!symlink("../../../packages/apps/demo/resources", "user/apps/demo/prefs"));
    assert(!pgs_clear_config(app) && !pgs_write_config(app, "bad"));
    assert(!unlink("user/apps/demo/prefs"));
    expect_text(factory, "{\"volume\":20}");

    assert(!unlink(factory) && !unlink("saved-template") && !unlink(manifest));
    assert(!rmdir("packages/apps/demo/resources") && !rmdir("packages/apps/demo/base"));
    assert(!rmdir("packages/apps/demo") && !rmdir("packages/apps") && !rmdir("packages"));
    assert(!rmdir("user/apps/demo") && !rmdir("user/apps") && !rmdir("user"));
}

int main(void)
{
    char tmp[PGS_PATH_MAX], original[PGS_PATH_MAX], parent[PGS_PATH_MAX];
    int n = snprintf(tmp, sizeof(tmp), "%s/pgs-test.XXXXXX", getenv("TMPDIR") ?: "/tmp");
    assert(n > 0 && (size_t)n < sizeof(tmp) && mkdtemp(tmp));
    assert(!setenv("PGS_SHARE_DIR", ".", 1) && !setenv("PGS_DATA_DIR", tmp, 1));
    check_selection("keyboard", "resources/themes/default/config.json");
    check_selection("nes", "resources/roms/Mario.nes");
    assert(pgs_paths_init("flappybird") && pgs_write_data("best", "43", 2));
    assert(pgs_clear_config(pgs_paths()));
    char * score = pgs_read_data("best");
    assert(score && !strcmp(score, "43"));
    free(score);
    assert(pgs_data_file(parent, "best") && !unlink(parent) && !rmdir(pgs_paths()->data));
    assert(pgs_path_join(parent, tmp, "apps") && !rmdir(parent));
    assert(getcwd(original, sizeof(original)) && !chdir(tmp));
    check_recovery();
    assert(!chdir(original) && !rmdir(tmp));
    return 0;
}
