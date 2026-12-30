#include "theme_preview.h"
#include "theme_navigation.h"
#include "lvgl/lvgl.h"
#include <assert.h>
#include <errno.h>
#include <stdlib.h>
#include <string.h>
#include <sys/wait.h>
#include <unistd.h>

static void navigation(void)
{
    unsigned index      = 0;
    theme_focus_t focus = THEME_CAROUSEL;
    assert(theme_neighbor(0, 1, true) == 0 && theme_neighbor(0, 1, false) == 0);
    assert(theme_neighbor(0, 2, true) == 1 && theme_neighbor(0, 2, false) == 1);
    for(unsigned count = 1; count <= 6; count++) {
        for(unsigned i = 0; i < count * 2; ++i) {
            focus = theme_move(focus, &index, count, LV_KEY_RIGHT);
            assert(focus == THEME_CAROUSEL && index == (i + 1) % count);
        }
        for(unsigned i = 0; i < count * 2; ++i) {
            focus = theme_move(focus, &index, count, LV_KEY_LEFT);
            assert(focus == THEME_CAROUSEL && index == count - 1 - i % count);
        }
    }
    index = 2;
    focus = theme_move(focus, &index, 4, LV_KEY_UP);
    assert(focus == THEME_SCAN && index == 2);
    assert(theme_move(focus, &index, 4, LV_KEY_LEFT) == THEME_SCAN);
    focus = theme_move(focus, &index, 4, LV_KEY_RIGHT);
    assert(focus == THEME_DESKTOP && index == 2);
    assert(theme_move(focus, &index, 4, LV_KEY_RIGHT) == THEME_DESKTOP);
    assert(theme_move(focus, &index, 4, LV_KEY_LEFT) == THEME_SCAN);
    focus = theme_move(focus, &index, 4, LV_KEY_DOWN);
    assert(focus == THEME_CAROUSEL && index == 2);
    index = 0;
    assert(theme_move(THEME_SCAN, &index, 0, LV_KEY_DOWN) == THEME_SCAN);
    assert(theme_move(THEME_SCAN, &index, 0, LV_KEY_RIGHT) == THEME_DESKTOP && index == 0);
}

static theme_entry_t * find(theme_catalog_t * catalog, unsigned source, const char * name)
{
    for(unsigned i = 0; i < catalog->count; ++i) {
        theme_entry_t * e = &catalog->items[i];
        if(e->source == source && !strcmp(e->name, name)) return e;
    }
    assert(0 && "missing theme");
    return NULL;
}

static preview_result_t render(const theme_entry_t * e, bool cancel)
{
    theme_job_t job = {0};
    assert(theme_preview_start(&job, e));
    pid_t pid = job.pid;
    assert(pid > 0 && !theme_preview_start(&job, e));
    if(cancel) theme_preview_cancel(&job);
    preview_result_t result;
    do {
        usleep(5000);
        lv_tick_inc(5);
        result = theme_preview_poll(&job, e);
    } while(result == PREVIEW_BUSY);
    assert(!job.file && !job.pid && waitpid(pid, NULL, WNOHANG) == -1 && errno == ECHILD);
    return result;
}

static void timed_out(const theme_entry_t * entry)
{
    theme_job_t job = {.file = tmpfile(), .started = lv_tick_get()};
    assert(job.file);
    job.pid = fork();
    assert(job.pid >= 0);
    if(!job.pid) {
        alarm(5);
        pause();
        _exit(1);
    }
    pid_t worker = job.pid;
    lv_tick_inc(9000);
    preview_result_t result;
    do {
        result = theme_preview_poll(&job, entry);
        usleep(1000);
    } while(result == PREVIEW_BUSY);
    assert(result == PREVIEW_FAILED && waitpid(worker, NULL, WNOHANG) == -1 && errno == ECHILD);
}

int main(int argc, char ** argv)
{
    if(argc == 3 && !strcmp(argv[1], "--theme-preview")) _exit(theme_preview_render(argv[2]));
    assert(argc == 3);
    navigation();
    assert(!setenv("PGS_SHARE_DIR", argv[1], 1));
    assert(!setenv("PGS_DATA_DIR", argv[2], 1));
    assert(access(argv[2], F_OK) && errno == ENOENT);
    assert(pgs_paths_init("keyboard"));
    lv_init();
    theme_catalog_t catalog = {0};
    theme_catalog_read(&catalog);
    theme_entry_t * a = find(&catalog, 0, "default");
    theme_entry_t * b = find(&catalog, 0, "蒜皮小鸟");
    assert(!a->cached && !b->cached);
    assert(render(a, true) == PREVIEW_CANCELLED && !theme_preview_read(a, NULL));
    assert(render(a, false) == PREVIEW_OK && render(b, false) == PREVIEW_OK);
    static uint8_t pixels[PREVIEW_WIDTH * PREVIEW_HEIGHT * 4], other[sizeof(pixels)];
    assert(theme_preview_read(a, pixels) && theme_preview_read(b, other));
    assert(memcmp(pixels, other, sizeof(pixels)));
    timed_out(a);
    assert(theme_preview_read(a, other) && !memcmp(pixels, other, sizeof(pixels)));
    assert(pgs_write_data(b->cache, "damaged", 7));
    assert(!theme_preview_read(b, other));
    assert(render(b, false) == PREVIEW_OK && theme_preview_read(b, other));
    char * original = pgs_read_config(pgs_paths());
    assert(original);
    const char * long_name = "一二三四五六七八九十一二三四五六七八九十一二三四五六七八九十末尾";
    char name[256];
    snprintf(name, sizeof(name), "themes/%s多余/config.json", long_name);
    assert(pgs_write_data(name, "{", 1));
    assert(pgs_write_data("themes/default/config.json", "{}", 2));
    theme_catalog_read(&catalog);
    a = find(&catalog, 0, "default");
    b = find(&catalog, 0, "蒜皮小鸟");
    assert(a->cached && b->cached);
    assert(strcmp(a->cache, find(&catalog, 1, "default")->cache));
    theme_entry_t * bad = find(&catalog, 1, long_name);
    assert(!bad->cached && render(bad, false) == PREVIEW_FAILED);
    assert(!theme_preview_read(bad, NULL));
    char old[sizeof(bad->cache)];
    strcpy(old, bad->cache);
    assert(pgs_write_data(name, "{}", 2));
    theme_catalog_read(&catalog);
    assert(strcmp(old, find(&catalog, 1, long_name)->cache));
    char * saved = pgs_read_config(pgs_paths());
    assert(saved && !strcmp(original, saved));
    free(original);
    free(saved);
    free(catalog.items);
    lv_deinit();
    return 0;
}
