#include "pgs_startup.h"
#include "pgs_modules.h"
#include "pgs_utils.h"

#include <pthread.h>
#include <stdatomic.h>
#include <stdlib.h>
#include <unistd.h>

static lv_obj_t * cover;
static const lv_image_dsc_t * icon;
static uint32_t last_frame;

static void free_icon(void)
{
    if(!icon) return;
    lv_image_cache_drop(icon);
    pgs_libpng_free(icon);
    icon = NULL;
}

void pgs_startup_begin(const char * app)
{
    pgs_lvgl_init(app);
    lv_display_t * display = lv_display_get_default();
    if(!display) exit(EXIT_FAILURE);

    /* Above app widgets and their top-layer popups. A press during startup
     * belongs to this cover, not to a button that will appear underneath. */
    cover = lv_obj_create(lv_display_get_layer_sys(display));
    lv_obj_remove_style_all(cover);
    lv_obj_set_size(cover, lv_pct(100), lv_pct(100));
    lv_obj_add_flag(cover, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_remove_flag(cover, LV_OBJ_FLAG_SCROLLABLE | LV_OBJ_FLAG_CLICK_FOCUSABLE);
    lv_obj_set_style_bg_color(cover, lv_color_hex(0x090e17), 0);
    lv_obj_set_style_bg_opa(cover, LV_OPA_COVER, 0);

    lv_obj_t * orbit = lv_spinner_create(cover);
    lv_spinner_set_anim_params(orbit, 1150, 85);
    lv_obj_set_size(orbit, 148, 148);
    lv_obj_center(orbit);
    lv_obj_remove_flag(orbit, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_set_style_arc_width(orbit, 3, LV_PART_MAIN);
    lv_obj_set_style_arc_width(orbit, 3, LV_PART_INDICATOR);
    lv_obj_set_style_arc_color(orbit, lv_color_hex(0x203042), LV_PART_MAIN);
    lv_obj_set_style_arc_color(orbit, lv_color_hex(0x78dcd2), LV_PART_INDICATOR);
    lv_obj_set_style_arc_rounded(orbit, true, LV_PART_INDICATOR);
    lv_obj_set_style_radius(orbit, LV_RADIUS_CIRCLE, 0);
    lv_obj_set_style_bg_color(orbit, lv_color_hex(0x101b2a), 0);
    lv_obj_set_style_bg_opa(orbit, LV_OPA_COVER, 0);
    lv_obj_set_style_shadow_color(orbit, lv_color_hex(0x1d5474), 0);
    lv_obj_set_style_shadow_width(orbit, 54, 0);
    lv_obj_set_style_shadow_opa(orbit, LV_OPA_30, 0);

    char path[PGS_PATH_MAX];
    if(pgs_path_join(path, pgs_paths()->meta, "icon.png")) icon = pgs_libpng_decode(path);
    if(icon && (icon->header.w != 96 || icon->header.h != 96)) free_icon();
    if(icon) {
        lv_obj_t * logo = lv_image_create(cover);
        lv_image_set_src(logo, icon);
        lv_obj_center(logo);
    } else {
        lv_obj_t * label = lv_label_create(cover);
        lv_label_set_text_fmt(label, "%.10s", app);
        lv_obj_set_style_text_color(label, lv_color_hex(0xe1f4ff), 0);
        lv_obj_center(label);
    }
    /* Commit actual pixels before any app-specific initialization. */
    lv_refr_now(display);
    last_frame = lv_tick_get();
}

typedef struct
{
    void (*work)(void *);
    void * context;
    atomic_bool done;
} preparation_t;

static void * prepare(void * data)
{
    preparation_t * job = data;
    job->work(job->context);
    atomic_store(&job->done, true);
    return NULL;
}

void pgs_startup_prepare(void (*work)(void *), void * context)
{
    if(!work) return;
    preparation_t job = {.work = work, .context = context};
    atomic_init(&job.done, false);
    pthread_t worker;
    if(!cover || pthread_create(&worker, NULL, prepare, &job)) {
        work(context);
        return;
    }
    while(!atomic_load(&job.done)) {
        if(lv_tick_elaps(last_frame) >= 16) {
            lv_timer_handler();
            last_frame = lv_tick_get();
        }
        usleep(1000);
    }
    pthread_join(worker, NULL);
}

void pgs_startup_step(void)
{
    if(!cover || lv_tick_elaps(last_frame) < 32) return;
    lv_refr_now(lv_obj_get_display(cover));
    last_frame = lv_tick_get();
}

void pgs_startup_ready(lv_group_t * group, uint32_t fade_ms)
{
    if(cover) {
        /* Use the launch page itself as the fade layer. No second black
         * frame between the logo and a page that is already ready. */
        lv_obj_move_to_index(cover, -1);
        if(fade_ms) {
            lv_obj_fade_out(cover, fade_ms, 0);
            uint32_t start = lv_tick_get();
            while(lv_tick_elaps(start) < fade_ms) {
                lv_timer_handler();
                usleep(5000);
            }
        }
        for(lv_indev_t * input = lv_indev_get_next(NULL); input; input = lv_indev_get_next(input)) {
            if(lv_indev_get_state(input) == LV_INDEV_STATE_PRESSED) lv_indev_wait_release(input);
        }
        lv_obj_delete(cover);
        cover = NULL;
        free_icon();
        lv_refr_now(lv_display_get_default());
    }
    if(pgs_get_keyboard()) lv_indev_set_group(pgs_get_keyboard(), group);
}
