#include "keyboard_params.h"
#include "pgs_anim.h"
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

static struct keyboard_params * parse(const char * data, size_t size)
{
    char path[] = "/tmp/escreen-keyboard-XXXXXX";
    int fd      = mkstemp(path);
    assert(fd >= 0);
    assert(write(fd, data, size) == (ssize_t)size);
    assert(close(fd) == 0);
    struct keyboard_params * result = keyboard_params_parse(path);
    assert(unlink(path) == 0);
    return result;
}

#define PARSE(text) parse(text, sizeof(text) - 1)
#define VIDEO                                                                                                          \
    "{\"enable\":true,\"align\":\"default\",\"anim\":\"fade\",\"color\":\"FFFFFFFF\",\"x\":0,\"y\":0,\"radius\":0"

static void check_indicator_reset(void)
{
    lv_display_t * display = lv_display_create(536, 240);
    lv_obj_t * battery     = lv_obj_create(lv_screen_active());
    lv_obj_t * output      = lv_obj_create(lv_screen_active());
    uint16_t initial       = lv_anim_count_running();
    pgs_animation_blink_fade(battery, 250, 250, LV_ANIM_REPEAT_INFINITE, 255);
    pgs_animation_blink_fade(output, 1000, 1000, LV_ANIM_REPEAT_INFINITE, 255);
    pgs_animation_stop(NULL);
    assert(lv_anim_get(battery, NULL) && lv_anim_get(output, NULL));
    pgs_animation_stop(output);
    assert(!lv_anim_get(output, NULL) && lv_anim_get(battery, NULL));
    pgs_animation_stop(battery);
    assert(lv_anim_count_running() == initial);
    lv_display_delete(display);
}

int main(int argc, char ** argv)
{
    lv_init();
    check_indicator_reset();
    assert(argc > 1);
    for(int i = 1; i < argc; ++i) {
        struct keyboard_params * theme = keyboard_params_parse(argv[i]);
        assert(theme && theme->states_count);
        keyboard_params_delete(theme);
    }
    assert(!PARSE(""));
    assert(!PARSE("[]"));
    assert(!PARSE("{}junk"));
    assert(!PARSE("{}\0trailing"));
    struct keyboard_params * theme =
        PARSE("{\"keyanim\":{\"waitanims\":[{}]},\"videos\":[" VIDEO "}," VIDEO ",\"paths\":null}," VIDEO
              ",\"paths\":[]}," VIDEO ",\"paths\":[null,7,\"\"]}," VIDEO ",\"paths\":[\"a\",null,\"\",\"b\"]}," VIDEO
              ",\"paths\":[\"1\",\"2\",\"3\",\"4\",\"5\",\"6\",\"7\",\"8\",\"9\",\"10\"]}]}");
    assert(theme && !theme->keyanim && theme->videos_count == 2);
    assert(theme->videos[0].count == 2 && !strcmp(theme->videos[0].paths[1], "b"));
    assert(theme->videos[1].count == 10 && !strcmp(theme->videos[1].paths[9], "10"));
    keyboard_params_delete(theme);
    lv_deinit();
    return 0;
}
