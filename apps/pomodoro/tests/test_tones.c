#include "pgs_paths.h"
#include "preferences.h"
#include "tones.h"

#include <assert.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

/* Exercise the installed-file interface against the source bundle, with
 * a private data root even when a simulator is already running. */
int main(void)
{
    char root[] = "/tmp/pomodoro-test-XXXXXX";
    assert(mkdtemp(root));
    assert(!setenv("PGS_DATA_DIR", root, 1));
    assert(pgs_paths_init("pomodoro"));
    tones_scan();
    int bundled = tones_count();
    assert(bundled == 10);
    for(int i = 0; i < bundled; i++) {
        const tone_t * tone = tone_at(i);
        assert(tone && !tone->custom && tone->duration_ms > 0 && *tone->title);
        assert(tone_index(tone->file) == i);
        assert(!strstr(tone->title, ".wav"));
        FILE * fp = tone_open(tone);
        assert(fp);
        fclose(fp);
    }

    pomodoro_t t = {0};
    assert(pgs_write_config(pgs_paths(), "{\"focus\":13,\"rounds\":2,\"bell\":false}"));
    load_preferences(&t);
    assert(tone_index(t.prefs.tone) == 0 && t.prefs.rounds == 2 && !t.prefs.bell);

    char path[PGS_PATH_MAX];
    assert(pgs_path_join(path, pgs_paths()->dir, "resources/ringtones/03-清脆气泡.wav"));
    FILE * src = fopen(path, "rb");
    assert(src && !fseek(src, 0, SEEK_END));
    long size = ftell(src);
    assert(size > 44);
    rewind(src);
    char * bytes = malloc(size);
    assert(bytes && fread(bytes, 1, size, src) == (size_t)size);
    fclose(src);
    const char * file = "00-我的 \"小铃\".WAV";
    char rel[300];
    snprintf(rel, sizeof(rel), "ringtones/%s", file);
    assert(pgs_write_data(rel, bytes, size));
    assert(pgs_write_data("ringtones/01-双声铃.wav", bytes, size));
    assert(pgs_write_data("ringtones/02-暖音单铃.wav", bytes, 43));
    assert(pgs_write_data("ringtones/invalid.wav", "not audio", 9));
    free(bytes);
    assert(pgs_data_file(path, "ringtones/link.wav"));
    assert(!symlink(file, path));
    tones_scan();
    assert(tones_count() == bundled + 1);
    assert(tone_at(0)->custom && !strcmp(tone_at(0)->title, "我的 \"小铃\""));
    assert(tone_at(1)->custom && !tone_at(2)->custom);
    assert(!memcmp(tone_at(0)->bars, tone_at(3)->bars, TONE_BARS));
    strcpy(t.prefs.tone, file);
    assert(save_preferences(&t.prefs));
    load_preferences(&t);
    assert(!strcmp(t.prefs.tone, file) && t.prefs.minutes[FOCUS] == 13 && !t.prefs.bell);

    assert(!unlink(path));
    assert(pgs_data_file(path, rel) && !unlink(path));
    assert(!tone_open(tone_at(0)));
    tones_scan();
    assert(tones_count() == bundled && tone_index(t.prefs.tone) == 0);
    assert(pgs_data_file(path, "ringtones/01-双声铃.wav") && !unlink(path));
    assert(pgs_data_file(path, "ringtones/02-暖音单铃.wav") && !unlink(path));
    assert(pgs_data_file(path, "ringtones/invalid.wav") && !unlink(path));
    assert(pgs_path_join(path, pgs_paths()->data, "ringtones") && !rmdir(path));
    assert(pgs_clear_config(pgs_paths()));
    assert(!rmdir(pgs_paths()->data));
    assert(pgs_path_join(path, root, "apps") && !rmdir(path));
    assert(!rmdir(root));
    return 0;
}
