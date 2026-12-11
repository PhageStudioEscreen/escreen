#include <unistd.h>
#include "lvgl/lvgl.h"
#include "pgs_transition.h"

/* Animation completion flag: the anim callback runs from lv_timer_handler(),
 * while the blocking driver loop below polls this flag. */
static volatile bool pgs_transition_done;

static void pgs_transition_opa_cb(void * obj, int32_t value)
{
    lv_obj_set_style_opa((lv_obj_t * )obj, (lv_opa_t)value, LV_PART_MAIN | LV_STATE_DEFAULT);
}

static void pgs_transition_fade_in_done_cb(lv_anim_t * a)
{
    LV_UNUSED(a);
    /* The overlay reached full transparency: remove it so it no longer
     * covers the app UI (and no longer forces a full-screen redraw every
     * frame). */
    if(a->var != NULL) {
        lv_obj_delete((lv_obj_t * )a->var);
    }
    pgs_transition_done = true;
}

/* Create a full-screen, input-inert black overlay on the top layer so it
 * covers both the active screen and anything already drawn on the top layer
 * (e.g. the backlist). */
static lv_obj_t * pgs_transition_overlay_create(void)
{
    lv_obj_t * ov = lv_obj_create(lv_layer_top());

    lv_obj_remove_style_all(ov);
    lv_obj_set_size(ov, lv_display_get_horizontal_resolution(lv_display_get_default()),
                    lv_display_get_vertical_resolution(lv_display_get_default()));
    lv_obj_align(ov, LV_ALIGN_CENTER, 0, 0);
    lv_obj_set_style_bg_color(ov, lv_color_black(), LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_set_style_bg_opa(ov, LV_OPA_COVER, LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_set_style_border_width(ov, 0, LV_PART_MAIN | LV_STATE_DEFAULT);

    /* Never interactive: the overlay must not eat clicks/keys, and it must
     * not take focus from the app UI underneath. */
    lv_obj_clear_flag(ov, LV_OBJ_FLAG_CLICKABLE | LV_OBJ_FLAG_CLICK_FOCUSABLE | LV_OBJ_FLAG_SCROLLABLE |
                         LV_OBJ_FLAG_PRESS_LOCK);

    /* Draw above everything else on the top layer (move to the last child
     * index; lv_obj_move_foreground does not exist in this LVGL version). */
    lv_obj_move_to_index(ov, (int32_t)lv_obj_get_child_count(lv_layer_top()) - 1);

    return ov;
}

static void pgs_transition_fade_out_done_cb(lv_anim_t * a)
{
    LV_UNUSED(a);
    /* Fade-out: the overlay stays at full black until the process exits, so
     * the next owner takes over a black screen instead of a hard cut. */
    pgs_transition_done = true;
}

/* Run the LVGL timer loop until the animation completes. */
static void pgs_transition_run(uint32_t from, uint32_t to, uint32_t duration_ms, bool delete_on_done)
{
    lv_obj_t * ov = pgs_transition_overlay_create();
    if(ov == NULL) {
        return;
    }

    lv_obj_set_style_opa(ov, (lv_opa_t)from, LV_PART_MAIN | LV_STATE_DEFAULT);

    pgs_transition_done = false;

    lv_anim_t a;
    lv_anim_init(&a);
    lv_anim_set_var(&a, ov);
    lv_anim_set_exec_cb(&a, pgs_transition_opa_cb);
    lv_anim_set_values(&a, from, to);
    lv_anim_set_duration(&a, duration_ms);
    lv_anim_set_path_cb(&a, lv_anim_path_ease_in_out);

    if(delete_on_done) {
        lv_anim_set_completed_cb(&a, pgs_transition_fade_in_done_cb);
    } else {
        lv_anim_set_completed_cb(&a, pgs_transition_fade_out_done_cb);
    }

    lv_anim_start(&a);

    while(!pgs_transition_done) {
        lv_timer_handler();
        usleep(1000);
    }
}

void pgs_transition_fade_in(uint32_t duration_ms)
{
    if(lv_display_get_default() == NULL) {
        return;
    }

    /* Black (255) -> transparent (0): the app UI is revealed underneath. */
    pgs_transition_run(LV_OPA_COVER, LV_OPA_TRANSP, duration_ms, true);
}

void pgs_transition_fade_out(uint32_t duration_ms)
{
    if(lv_display_get_default() == NULL) {
        return;
    }

    /* Transparent (0) -> black (255): hide the app UI before handing the
     * display over. The overlay stays covering the screen afterwards. */
    pgs_transition_run(LV_OPA_TRANSP, LV_OPA_COVER, duration_ms, false);
}