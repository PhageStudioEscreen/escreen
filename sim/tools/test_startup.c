/* Exercised with an isolated SDL display by tools/tests/test_startup.py. */
#include <assert.h>
#include <pthread.h>
#include <string.h>
#include <unistd.h>
#include "pgs_startup.h"
#include "pgs_utils.h"
#include "pgs_desktop_style.h"

static pthread_t main_thread;
static unsigned frames;

static void refresh(lv_event_t * event)
{
    (void)event;
    assert(pthread_equal(main_thread, pthread_self()));
    frames++;
}

static void slow_data(void * data)
{
    assert(!pthread_equal(main_thread, pthread_self()));
    usleep(250000);
    *(bool *)data = true;
}

int main(int argc, char ** argv)
{
    alarm(8);
    assert(argc == 2);
    main_thread = pthread_self();
    pgs_startup_begin("setting");
    uint32_t first_frame = lv_tick_get();
    lv_obj_t * layer     = lv_layer_sys();
    uint32_t count       = lv_obj_get_child_count(layer);
    assert(count > 0);
    lv_obj_t * cover = lv_obj_get_child(layer, -1);
    assert(lv_obj_get_width(cover) == 536 && lv_obj_get_height(cover) == 240);
    lv_obj_t * content = lv_obj_get_child(cover, -1);
    assert(lv_obj_get_child_count(content) == 6);
    lv_obj_t * card = lv_obj_get_child(content, 0);
    lv_obj_t * logo = lv_obj_get_child(card, 0);
    assert(lv_obj_get_style_radius(card, 0) == PGS_CARD_RADIUS);
    assert(lv_obj_get_x(card) == 220 && lv_obj_get_y(card) >= 58 && lv_obj_get_y(card) <= 71);
    lv_obj_t * first = lv_obj_get_child(content, 1);
    assert(lv_obj_get_width(first) == PGS_DOT_SIZE);
    assert(lv_obj_get_style_bg_opa(first, 0) > PGS_DOT_DIM);
    if(!strcmp(argv[1], "icon")) {
        for(int i = 0; i <= 1; ++i) {
            lv_obj_t * edge = lv_obj_get_child(cover, -2 - i);
            assert(lv_obj_check_type(edge, &lv_image_class));
            assert(lv_obj_get_width(edge) == 536 && lv_obj_get_height(edge) == PGS_DIVIDER_HEIGHT);
            assert(lv_obj_get_y(edge) == (i ? 0 : 240 - PGS_DIVIDER_HEIGHT));
        }
        assert(lv_obj_check_type(logo, &lv_image_class));
        assert(lv_obj_get_width(logo) == 96 && lv_obj_get_height(logo) == 96);
        assert(lv_obj_get_x(logo) == 0 && lv_obj_get_y(logo) == 0);
    } else {
        assert(lv_obj_check_type(logo, &lv_label_class));
        assert(!strcmp(lv_label_get_text(logo), "setting"));
    }
    lv_display_add_event_cb(lv_display_get_default(), refresh, LV_EVENT_FLUSH_FINISH, NULL);
    lv_opa_t initial = lv_obj_get_style_bg_opa(first, 0);
    bool done        = false;
    pgs_startup_prepare(slow_data, &done);
    assert(done && frames >= 2 && lv_obj_get_style_bg_opa(first, 0) < initial);
    assert(lv_obj_get_y(card) == 58);
    assert(lv_obj_get_style_transform_scale_x(card, 0) < PGS_CARD_SCALE);
    assert(lv_obj_get_style_transform_scale_x(card, 0) == lv_obj_get_style_transform_scale_y(card, 0));
    assert(lv_indev_get_group(pgs_get_keyboard()) == NULL);
    lv_group_t * group = lv_group_create();
    lv_group_add_obj(group, lv_button_create(lv_screen_active()));
    /* A fast build (including apps with no fade) must keep animating.
     * A slow build has already paid the minimum time before ready(). */
    bool slow = !strcmp(argv[1], "fallback");
    if(slow) {
        usleep(900000);
        pgs_startup_step();
    }
    uint32_t ready  = lv_tick_get();
    unsigned before = frames;
    pgs_startup_ready(group, slow ? 100 : 0);
    if(slow) {
        assert(lv_tick_elaps(ready) >= 100 && lv_tick_elaps(ready) < 600);
    } else {
        assert(lv_tick_elaps(first_frame) >= 999 && lv_tick_elaps(first_frame) < 1400);
        assert(frames > before + 10);
    }
    assert(lv_indev_get_group(pgs_get_keyboard()) == group);
    assert(lv_obj_get_child_count(layer) == count - 1);
    pgs_startup_step(); /* A late step must be a no-op, not a use-after-free. */
    return 0;
}
