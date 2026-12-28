/* Exercised with an isolated SDL display by tools/tests/test_startup.py. */
#include <assert.h>
#include <pthread.h>
#include <string.h>
#include <unistd.h>
#include "pgs_startup.h"
#include "pgs_utils.h"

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
    alarm(6);
    assert(argc == 2);
    main_thread = pthread_self();
    pgs_startup_begin("setting");
    lv_obj_t * layer = lv_layer_sys();
    uint32_t count   = lv_obj_get_child_count(layer);
    assert(count > 0);
    lv_obj_t * cover = lv_obj_get_child(layer, -1);
    assert(lv_obj_get_width(cover) == 536 && lv_obj_get_height(cover) == 240);
    lv_obj_t * ring = lv_obj_get_child(cover, 0);
    lv_obj_t * logo = lv_obj_get_child(cover, 1);
    assert(lv_obj_check_type(ring, &lv_spinner_class));
    if(!strcmp(argv[1], "icon")) {
        assert(lv_obj_check_type(logo, &lv_image_class));
        assert(lv_obj_get_width(logo) == 96 && lv_obj_get_height(logo) == 96);
        assert(lv_obj_get_x(logo) == 220 && lv_obj_get_y(logo) == 72);
    } else {
        assert(lv_obj_check_type(logo, &lv_label_class));
        assert(!strcmp(lv_label_get_text(logo), "setting"));
    }
    lv_display_add_event_cb(lv_display_get_default(), refresh, LV_EVENT_FLUSH_FINISH, NULL);
    lv_value_precise_t angle = lv_arc_get_angle_end(ring);
    bool done                = false;
    pgs_startup_prepare(slow_data, &done);
    assert(done && frames >= 2 && lv_arc_get_angle_end(ring) != angle);
    assert(lv_indev_get_group(pgs_get_keyboard()) == NULL);
    lv_group_t * group = lv_group_create();
    lv_group_add_obj(group, lv_button_create(lv_screen_active()));
    pgs_startup_ready(group, 100);
    assert(lv_indev_get_group(pgs_get_keyboard()) == group);
    assert(lv_obj_get_child_count(layer) == count - 1);
    pgs_startup_step(); /* A late step must be a no-op, not a use-after-free. */
    return 0;
}
