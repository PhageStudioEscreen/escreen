#include "pgs_startup.h"
#include "pgs_preview.h"
#include "pgs_modules.h"
#include "pgs_utils.h"
#include "pgs_foreground.h"
#include "pgs_desktop_style.h"

#include <pthread.h>
#include <stdatomic.h>
#include <stdlib.h>
#include <unistd.h>

static lv_obj_t * cover;
static const lv_image_dsc_t * icon;
static const lv_image_dsc_t * divider;
static uint32_t first_frame;
static uint32_t last_frame;

enum { MIN_VISIBLE_MS = 1000 };
enum { DOTS = 5, DOT_PITCH = PGS_DOT_SIZE + PGS_DOT_GAP, SWEEP = (DOTS - 1) * 100 };

static void release_image(const lv_image_dsc_t ** image)
{
    if(!*image) return;
    lv_image_cache_drop(*image);
    pgs_libpng_free(*image);
    *image = NULL;
}

static lv_obj_t * decoration(lv_obj_t * parent, int width, int height)
{
    lv_obj_t * obj = lv_obj_create(parent);
    lv_obj_remove_style_all(obj);
    lv_obj_remove_flag(obj, LV_OBJ_FLAG_CLICKABLE | LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_size(obj, width, height);
    return obj;
}

static void desktop_background(int width, int height)
{
    /* Approximate the launcher's aurora with its rose and blue light pools.
     * Do not initialize a video decoder on the critical path to first paint. */
    lv_obj_set_style_bg_color(cover, lv_color_hex(0x06060e), 0);
    lv_obj_set_style_bg_opa(cover, LV_OPA_COVER, 0);
#if LV_USE_DRAW_SW_COMPLEX_GRADIENTS
    static lv_grad_dsc_t light[2];
    for(int i = 0; i < 2; ++i) {
        lv_obj_t * panel = decoration(cover, width / 2, height);
        lv_obj_set_x(panel, i ? width - width / 2 : 0);
        lv_color_t colors[] = {lv_color_hex(i ? 0x172444 : 0x32122b), lv_color_hex(0x06060e)};
        lv_gradient_init_stops(&light[i], colors, NULL, NULL, 2);
        int cx = i ? width / 2 : 0;
        int cy = i ? height / 6 : height * 5 / 6;
        lv_grad_radial_init(&light[i], cx, cy, width / 2 - cx, cy, LV_GRAD_EXTEND_PAD);
        lv_obj_set_style_bg_grad(panel, &light[i], 0);
        lv_obj_set_style_bg_opa(panel, LV_OPA_COVER, 0);
    }
#endif
    pgs_desktop_shade(cover, width, height);
    /* Use the actual desktop edge artwork once for both edges. A standalone
     * app preview may not have the menu installed; it still gets the aurora. */
    char path[PGS_PATH_MAX], name[64];
    lv_snprintf(name, sizeof(name), "apps/menu/resources/divider_%d.png", width);
    if(!pgs_path_join(path, pgs_share_dir(), name) || access(path, R_OK)) return;
    divider = pgs_libpng_decode(path);
    if(!divider || divider->header.w != width || divider->header.h != PGS_DIVIDER_HEIGHT) {
        release_image(&divider);
        return;
    }
    for(int i = 0; i < 2; ++i) {
        lv_obj_t * edge = lv_image_create(cover);
        lv_image_set_src(edge, divider);
        lv_obj_set_y(edge, i ? height - PGS_DIVIDER_HEIGHT : 0);
    }
}

static void settle(void * card, int32_t offset)
{
    lv_obj_set_y(card, offset);
}

static void breathe(void * obj, int32_t ms)
{
    lv_obj_t * card = lv_obj_get_child(obj, 0);
    int wave        = LV_TRIGO_SIN_MAX - lv_trigo_sin(90 + 360 * ms / PGS_BREATH_MS);
    int scale       = (12 * wave + LV_TRIGO_SIN_MAX) / (2 * LV_TRIGO_SIN_MAX);
    int dim         = (LV_OPA_COVER - PGS_BREATH_MIN) * wave / (2 * LV_TRIGO_SIN_MAX);
    lv_obj_set_style_transform_scale(card, PGS_CARD_SCALE - scale, 0);
    lv_obj_set_style_opa(card, LV_OPA_COVER - dim, 0);
    /* Cross-fade between the same small, fixed dots as the menu carousel. */
    int phase = 4 * SWEEP * ms / PGS_BREATH_MS % (2 * SWEEP);
    if(phase > SWEEP) phase = 2 * SWEEP - phase;
    for(int i = 0; i < DOTS; ++i) {
        int light = LV_MAX(0, 100 - abs(phase - i * 100));
        lv_obj_set_style_bg_opa(lv_obj_get_child(obj, i + 1), PGS_DOT_DIM + (LV_OPA_COVER - PGS_DOT_DIM) * light / 100,
                                0);
    }
}

static void desktop_card(const char * app)
{
    lv_obj_t * content = decoration(cover, lv_pct(100), lv_pct(100));
    lv_obj_t * card    = lv_obj_create(content);
    lv_obj_remove_style_all(card);
    lv_obj_remove_flag(card, LV_OBJ_FLAG_CLICKABLE | LV_OBJ_FLAG_SCROLLABLE);
    pgs_desktop_plate(card);
    lv_obj_align(card, LV_ALIGN_CENTER, 0, -1);

    char path[PGS_PATH_MAX];
    if(pgs_path_join(path, pgs_paths()->meta, "icon.png")) icon = pgs_libpng_decode(path);
    if(icon && (icon->header.w != PGS_CARD_SIZE || icon->header.h != PGS_CARD_SIZE)) release_image(&icon);
    if(icon) {
        lv_obj_t * logo = lv_image_create(card);
        lv_image_set_src(logo, icon);
        lv_obj_center(logo);
    } else {
        lv_obj_t * label = lv_label_create(card);
        lv_label_set_text_fmt(label, "%.10s", app);
        lv_obj_set_style_text_color(label, lv_color_hex(0xe8eaf2), 0);
        lv_obj_center(label);
    }
    for(int i = 0; i < DOTS; ++i) {
        lv_obj_t * dot = decoration(content, PGS_DOT_SIZE, PGS_DOT_SIZE);
        lv_obj_align(dot, LV_ALIGN_CENTER, (i - DOTS / 2) * DOT_PITCH, 62);
        lv_obj_set_style_radius(dot, LV_RADIUS_CIRCLE, 0);
        lv_obj_set_style_bg_color(dot, lv_color_white(), 0);
    }
    lv_anim_t a;
    lv_anim_init(&a);
    /* Start at the carousel's center, then lift to leave room for the dots. */
    lv_anim_set_var(&a, card);
    lv_anim_set_exec_cb(&a, settle);
    lv_anim_set_values(&a, -1, -14);
    lv_anim_set_duration(&a, PGS_CARD_SETTLE_MS);
    lv_anim_set_path_cb(&a, lv_anim_path_ease_out);
    lv_anim_start(&a);

    lv_anim_init(&a);
    lv_anim_set_var(&a, content);
    lv_anim_set_exec_cb(&a, breathe);
    lv_anim_set_values(&a, 0, PGS_BREATH_MS);
    lv_anim_set_duration(&a, PGS_BREATH_MS);
    lv_anim_set_repeat_count(&a, LV_ANIM_REPEAT_INFINITE);
    lv_anim_start(&a);
}

void pgs_startup_begin(const char * app)
{
    pgs_lvgl_init(app);
    lv_display_t * display = lv_display_get_default();
    if(!display) exit(EXIT_FAILURE);
    pgs_preview_open();

    /* Above app widgets and their top-layer popups. A press during startup
     * belongs to this cover, not to a button that will appear underneath. */
    cover = lv_obj_create(lv_display_get_layer_sys(display));
    lv_obj_remove_style_all(cover);
    lv_obj_set_size(cover, lv_pct(100), lv_pct(100));
    lv_obj_add_flag(cover, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_remove_flag(cover, LV_OBJ_FLAG_SCROLLABLE | LV_OBJ_FLAG_CLICK_FOCUSABLE);
    desktop_background(lv_display_get_horizontal_resolution(display), lv_display_get_vertical_resolution(display));
    desktop_card(app);
    /* Commit actual pixels before any app-specific initialization. */
    lv_refr_now(display);
    first_frame = last_frame = lv_tick_get();
}

static void animate_wait(void)
{
    if(lv_tick_elaps(last_frame) >= 16) {
        lv_timer_handler();
        last_frame = lv_tick_get();
    }
    usleep(1000);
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
    while(!atomic_load(&job.done)) animate_wait();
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
        /* Preparation and page construction count towards the minimum. */
        while(lv_tick_elaps(first_frame) < MIN_VISIBLE_MS) animate_wait();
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
        release_image(&icon);
        release_image(&divider);
        lv_refr_now(lv_display_get_default());
    }
    if(pgs_get_keyboard()) lv_indev_set_group(pgs_get_keyboard(), group);
    pgs_foreground_ready();
}
