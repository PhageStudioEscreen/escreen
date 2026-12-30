#include "theme_preview.h"
#include "theme_navigation.h"
#include "theme_picker.h"
#include "pgs_utils.h"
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
    assert(theme_neighbor(0, 0, true) == 0 && theme_neighbor(0, 0, false) == 0);
    assert(theme_neighbor(0, 1, true) == 0 && theme_neighbor(0, 1, false) == 0);
    assert(theme_neighbor(0, 2, true) == 1 && theme_neighbor(0, 2, false) == 0);
    assert(theme_neighbor(1, 2, true) == 1 && theme_neighbor(1, 2, false) == 0);
    for(unsigned count = 1; count <= 6; count++) {
        for(unsigned i = 0; i < count * 2; ++i) {
            focus = theme_move(focus, &index, count, LV_KEY_RIGHT);
            assert(focus == THEME_CAROUSEL && index == LV_MIN(i + 1, count - 1));
        }
        for(unsigned i = 0; i < count * 2; ++i) {
            focus = theme_move(focus, &index, count, LV_KEY_LEFT);
            assert(focus == THEME_CAROUSEL && index == (i + 1 < count ? count - 2 - i : 0));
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

static void advance_picker(uint32_t ms)
{
    lv_tick_inc(ms);
    lv_anim_refr_now();
}

static int frame_scale(lv_obj_t * frame)
{
    assert(lv_obj_get_child_count(frame) == 1);
    lv_obj_t * image = lv_obj_get_child(frame, 0);
    int scale        = lv_image_get_scale_x(image);
    assert(lv_image_get_scale_y(image) == scale);
    assert(lv_obj_get_style_width(frame, 0) == 536 * scale / LV_SCALE_NONE);
    assert(lv_obj_get_style_height(frame, 0) == 240 * scale / LV_SCALE_NONE);
    return scale;
}

static void picker_transition(lv_obj_t * theme)
{
    lv_obj_set_style_bg_opa(theme, LV_OPA_COVER, 0);
    lv_obj_set_style_bg_color(theme, lv_color_hex(0x2255AA), 0);
    theme_picker_key(LV_KEY_ESC);
    lv_obj_t * backdrop = lv_obj_get_child(lv_layer_top(), -1);
    lv_obj_t * menu     = lv_obj_get_child(backdrop, 0);
    lv_obj_t * guard    = lv_obj_get_child(backdrop, -1);
    lv_obj_t * frame    = lv_obj_get_child(guard, 0);
    assert(theme_picker_tick() && theme_picker_transitioning());
    assert(frame_scale(frame) == LV_SCALE_NONE && !lv_obj_has_flag(guard, LV_OBJ_FLAG_HIDDEN));
    const lv_draw_buf_t * snapshot = lv_image_get_src(lv_obj_get_child(frame, 0));
    assert(snapshot && snapshot->header.cf == LV_COLOR_FORMAT_XRGB8888);
    assert(snapshot->header.w == 536 && snapshot->header.h == 240);
    assert(((const lv_color32_t *)lv_draw_buf_goto_xy(snapshot, 268, 120))->blue == 0xAA);
    advance_picker(100);
    int scale = frame_scale(frame);
    assert(scale > LV_SCALE_NONE / 2 && scale < LV_SCALE_NONE);
    assert(lv_obj_get_style_y(menu, 0) == 0 && lv_obj_get_style_opa(menu, 0) > 0);
    theme_picker_key(LV_KEY_ESC);
    assert(frame_scale(frame) == scale);
    advance_picker(30);
    int reverse = frame_scale(frame);
    assert(reverse > scale && reverse < LV_SCALE_NONE);
    theme_picker_key(LV_KEY_ESC);
    assert(frame_scale(frame) == reverse && lv_image_get_src(lv_obj_get_child(frame, 0)) == snapshot);
    advance_picker(400);
    assert(theme_picker_tick() && !theme_picker_transitioning());
    assert(!lv_obj_get_child_count(frame) && lv_obj_has_flag(guard, LV_OBJ_FLAG_HIDDEN));
    assert(lv_obj_get_style_x(frame, 0) == 134 && lv_obj_get_style_y(frame, 0) == 46);
    assert(lv_obj_get_style_radius(frame, 0) == 10);

    /* Closing takes a new frame of the hidden theme, not the menu or a
     * replay of the frame captured before live indicators were cleared. */
    lv_obj_set_style_bg_color(theme, lv_color_hex(0x2255BB), 0);
    lv_obj_add_flag(theme, LV_OBJ_FLAG_HIDDEN);
    theme_picker_key(LV_KEY_RIGHT);
    advance_picker(80);
    theme_picker_key(LV_KEY_ESC);
    theme_picker_key(LV_KEY_ENTER); /* Never apply a card while dismissing. */
    advance_picker(80);
    assert(frame_scale(frame) == LV_SCALE_NONE / 2); /* Recenter the active card before growing. */
    snapshot = lv_image_get_src(lv_obj_get_child(frame, 0));
    assert(((const lv_color32_t *)lv_draw_buf_goto_xy(snapshot, 268, 120))->blue == 0xBB);
    advance_picker(170);
    assert(theme_picker_tick() && theme_picker_transitioning());
    assert(frame_scale(frame) > LV_SCALE_NONE / 2 && frame_scale(frame) < LV_SCALE_NONE);
    advance_picker(400);
    assert(!theme_picker_tick() && !theme_picker_transitioning() && lv_obj_has_flag(backdrop, LV_OBJ_FLAG_HIDDEN));
    assert(!lv_obj_get_child_count(frame));
    lv_obj_remove_flag(theme, LV_OBJ_FLAG_HIDDEN);

    for(int i = 0; i < 12; ++i) {
        theme_picker_key(LV_KEY_ESC);
        advance_picker(i * 25);
        theme_picker_key(LV_KEY_ESC);
        advance_picker(400);
        assert(!theme_picker_tick() && lv_obj_get_child(lv_layer_top(), -1) == backdrop);
        assert(!lv_obj_get_child_count(frame));
    }

    /* An unusable snapshot must leave a fully functional fading menu. */
    lv_obj_set_width(theme, 500);
    theme_picker_key(LV_KEY_ESC);
    advance_picker(100);
    assert(!lv_obj_get_child_count(frame) && lv_obj_get_style_bg_opa(backdrop, 0) == LV_OPA_TRANSP);
    assert(lv_obj_get_style_opa(menu, 0) > 0 && lv_obj_get_style_opa(menu, 0) < LV_OPA_COVER);
    advance_picker(400);
    theme_picker_key(LV_KEY_ESC);
    advance_picker(400);
    assert(!theme_picker_tick());
    lv_obj_set_width(theme, 536);
}

/* A clean exit is the original regression, not proof of a restart. Only
 * the fresh executable, after reading back the selection, returns REENTERED. */
enum { REENTERED = 42 };

static void restart_selection(const theme_entry_t * current, const theme_entry_t * other)
{
    pid_t child = fork();
    assert(child >= 0);
    if(!child) {
        alarm(5);
        /* LVGL's draw worker does not survive fork. A real snapshot
         * needs an independently initialized renderer. */
        execl("/proc/self/exe", "test_keyboard_preview", "--test-picker", current->path, other->path, (char *)NULL);
        _exit(1);
    }
    int status;
    assert(waitpid(child, &status, 0) == child && WIFEXITED(status) && WEXITSTATUS(status) == REENTERED);
}

int main(int argc, char ** argv)
{
    if(argc == 4 && !strcmp(argv[1], "--test-picker")) {
        assert(!setenv("KEYBOARD_TEST_EXPECT", argv[3], 1));
        assert(pgs_paths_init("keyboard"));
        lv_init();
        assert(lv_display_create(536, 240));
        base_font_14 = base_font_16 = base_font_18 = base_font_20 = (lv_font_t *)LV_FONT_DEFAULT;
        lv_obj_t * theme                                          = lv_obj_create(lv_screen_active());
        lv_obj_remove_style_all(theme);
        lv_obj_set_size(theme, 536, 240);
        theme_picker_init(theme, argv[2], NULL);
        picker_transition(theme);
        theme_picker_open();
        advance_picker(400);
        theme_picker_key(LV_KEY_LEFT);
        theme_picker_key(LV_KEY_ENTER);
        assert(theme_picker_transitioning());
        advance_picker(500);
        assert(!theme_picker_tick());

        theme_picker_open();
        advance_picker(400);
        theme_picker_key(LV_KEY_RIGHT);
        theme_picker_key(LV_KEY_ENTER);
        theme_picker_key(LV_KEY_ENTER);
        assert(theme_picker_tick());
        lv_tick_inc(1000);
        theme_picker_tick();
        _exit(1);
    }
    if(argc == 1 && getenv("KEYBOARD_TEST_EXPECT")) {
        char path[PGS_PATH_MAX];
        assert(pgs_paths_init("keyboard"));
        assert(!strcmp(pgs_load_selection(path), getenv("KEYBOARD_TEST_EXPECT")));
        return REENTERED;
    }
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
    restart_selection(a, b);
    assert(pgs_write_config(pgs_paths(), original));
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
