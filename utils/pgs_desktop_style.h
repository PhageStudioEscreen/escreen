#pragma once

#include "lvgl/lvgl.h"

/* Shared by the launcher's selected card and the foreground launch page.
 * Keep these in app code: no additional symbol is required from pgs_core. */
enum {
    PGS_CARD_SIZE      = 96,
    PGS_CARD_SCALE     = 277, /* 104 px at rest */
    PGS_CARD_RADIUS    = 20,
    PGS_CARD_PLATE     = 0x101418,
    PGS_CARD_PLATE_OPA = 166,
    PGS_CARD_SETTLE_MS = 180,
    PGS_BREATH_MS      = 2600,
    PGS_BREATH_MIN     = 235,
    PGS_DOT_SIZE       = 4,
    PGS_DOT_GAP        = 6,
    PGS_DOT_DIM        = 80,
    PGS_DIVIDER_HEIGHT = 5,
};

/* Place after the aurora and before dividers, controls and the selected card. */
static inline void pgs_desktop_shade(lv_obj_t * parent, int width, int height)
{
    for(int bottom = 0; bottom <= 1; ++bottom) {
        int size = bottom ? 96 : 34;
        if(size > height) continue;
        lv_obj_t * scrim = lv_obj_create(parent);
        lv_obj_remove_style_all(scrim);
        lv_obj_set_size(scrim, width, size);
        lv_obj_set_y(scrim, bottom ? height - size : 0);
        lv_obj_set_style_bg_opa(scrim, LV_OPA_COVER, 0);
        lv_obj_set_style_bg_color(scrim, lv_color_black(), 0);
        lv_obj_set_style_bg_grad_color(scrim, lv_color_black(), 0);
        lv_obj_set_style_bg_main_opa(scrim, bottom ? LV_OPA_TRANSP : 96, 0);
        lv_obj_set_style_bg_grad_opa(scrim, bottom ? 191 : LV_OPA_TRANSP, 0);
        lv_obj_set_style_bg_grad_dir(scrim, LV_GRAD_DIR_VER, 0);
        lv_obj_remove_flag(scrim, LV_OBJ_FLAG_CLICKABLE | LV_OBJ_FLAG_SCROLLABLE);
    }
}

static inline void pgs_desktop_plate(lv_obj_t * card)
{
    lv_obj_set_size(card, PGS_CARD_SIZE, PGS_CARD_SIZE);
    lv_obj_set_style_transform_pivot_x(card, PGS_CARD_SIZE / 2, 0);
    lv_obj_set_style_transform_pivot_y(card, PGS_CARD_SIZE / 2, 0);
    lv_obj_set_style_bg_color(card, lv_color_hex(PGS_CARD_PLATE), 0);
    lv_obj_set_style_bg_opa(card, PGS_CARD_PLATE_OPA, 0);
    lv_obj_set_style_radius(card, PGS_CARD_RADIUS, 0);
}
