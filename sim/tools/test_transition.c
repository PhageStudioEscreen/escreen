/* Headless regression for MENU clicks dispatched inside lv_timer_handler().
 * From the project root, after the default "source env.sh && pgs sim":
 *   /usr/bin/cc -DPC_SIM=1 -DPGS_SIM_FFMPEG=1 -I. -Iutils -Iapps/menu/src \
 *     $(/usr/bin/pkg-config --cflags sdl2 freetype2) sim/tools/test_transition.c \
 *     build-sim/libpgs_core_menu.a -lm -lz -lpthread -ldbus-1 -lpng -ljpeg \
 *     -lfreetype -lasound -lSDL2 -lavcodec -lavformat -lswscale -lavutil -o /tmp/test_transition
 *   /tmp/test_transition
 */
#include <assert.h>
#include <time.h>
#include <unistd.h>

#include "pgs_transition.h"

static bool fading;
static bool saw_intermediate;
static uint8_t brightness;
static bool returned;

static uint32_t ticks(void)
{
    struct timespec now;
    clock_gettime(CLOCK_MONOTONIC, &now);
    return now.tv_sec * 1000U + now.tv_nsec / 1000000;
}

static void flush(lv_display_t * display, const lv_area_t * area, uint8_t * data)
{
    LV_UNUSED(area);
    /* A white screen under a black overlay makes any RGB channel a
     * brightness probe. A hard cut straight to black must fail. */
    if(fading) {
        assert(data[0] <= brightness);
        if(data[0] > 0 && data[0] < 255) saw_intermediate = true;
    }
    brightness = data[0];
    lv_display_flush_ready(display);
}

static void click(lv_event_t * event)
{
    LV_UNUSED(event);
    assert(brightness == 255);
    fading = true;
    pgs_transition_fade_out(PGS_TRANSITION_MS);
    assert(saw_intermediate && brightness == 0);
    assert(lv_obj_get_child_count(lv_layer_top()) == 1);
    lv_obj_t * overlay = lv_obj_get_child(lv_layer_top(), 0);
    assert(lv_obj_get_style_opa(overlay, LV_PART_MAIN) == LV_OPA_COVER);
    returned = true;
}

static void fire_click(lv_timer_t * timer)
{
    lv_timer_pause(timer);
    lv_obj_send_event(lv_screen_active(), LV_EVENT_CLICKED, NULL);
}

int main(void)
{
    static uint32_t pixels[128 * 64];
    alarm(3); /* Fail instead of hanging if the timer loop is re-entered. */
    lv_init();
    lv_tick_set_cb(ticks);
    lv_display_t * display = lv_display_create(128, 64);
    lv_display_set_flush_cb(display, flush);
    lv_display_set_buffers(display, pixels, NULL, sizeof(pixels), LV_DISPLAY_RENDER_MODE_FULL);

    lv_obj_set_style_bg_color(lv_screen_active(), lv_color_white(), LV_PART_MAIN);
    pgs_transition_fade_in(80);
    lv_refr_now(display);
    assert(lv_obj_get_child_count(lv_layer_top()) == 0);
    lv_obj_add_event_cb(lv_screen_active(), click, LV_EVENT_CLICKED, NULL);
    lv_timer_create(fire_click, 5, NULL);
    while(!returned) {
        lv_timer_handler();
        usleep(1000);
    }
    return 0;
}
