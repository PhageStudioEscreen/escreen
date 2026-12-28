#include <unistd.h>
#include "lvgl/lvgl.h"
#include "pgs_transition.h"

static void pgs_transition_opa_cb(void * obj, int32_t value)
{
    lv_obj_set_style_opa((lv_obj_t *)obj, (lv_opa_t)value, LV_PART_MAIN | LV_STATE_DEFAULT);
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

static void pgs_transition_run(uint32_t from, uint32_t to, uint32_t duration_ms, bool fade_in)
{
    lv_obj_t * ov = pgs_transition_overlay_create();
    if(ov == NULL) {
        return;
    }

    lv_obj_set_style_opa(ov, (lv_opa_t)from, LV_PART_MAIN | LV_STATE_DEFAULT);

    lv_anim_t a;
    lv_anim_init(&a);
    lv_anim_set_var(&a, ov);
    lv_anim_set_exec_cb(&a, pgs_transition_opa_cb);
    lv_anim_set_values(&a, from, to);
    lv_anim_set_duration(&a, duration_ms);
    lv_anim_set_path_cb(&a, lv_anim_path_ease_in_out);

    if(!lv_anim_start(&a)) {
        lv_obj_delete(ov);
        return;
    }

    /* MENU, REBOOT and LOADER fade out from an input event. The outer
     * lv_timer_handler() is still running and rejects recursive calls.
     * Refresh just animations and the display in that case; do not
     * dispatch more input while handing over the screen. */
    while(lv_anim_get(ov, pgs_transition_opa_cb)) {
        if(fade_in) {
            lv_timer_handler();
        } else {
            lv_refr_now(lv_obj_get_display(ov));
        }
        usleep(1000);
    }

    if(fade_in) lv_obj_delete(ov);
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
