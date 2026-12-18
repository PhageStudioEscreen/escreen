#include "ui/view.h"

void ui_clickable(lv_obj_t * obj, lv_event_cb_t cb, int data)
{
    lv_obj_add_flag(obj, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_add_event_cb(obj, cb, LV_EVENT_CLICKED, (void *)(intptr_t)data);
}

lv_obj_t * ui_box(lv_obj_t * parent, int x, int y, int width, int height, int radius, uint32_t color)
{
    lv_obj_t * obj = lv_obj_create(parent);
    lv_obj_remove_style_all(obj);
    lv_obj_remove_flag(obj, LV_OBJ_FLAG_SCROLLABLE | LV_OBJ_FLAG_CLICKABLE | LV_OBJ_FLAG_CLICK_FOCUSABLE);
    lv_obj_set_pos(obj, x, y);
    lv_obj_set_size(obj, width, height);
    if(radius) lv_obj_set_style_radius(obj, radius, 0);
    if(color != NO_FILL) {
        lv_obj_set_style_bg_color(obj, lv_color_hex(color), 0);
        lv_obj_set_style_bg_opa(obj, LV_OPA_COVER, 0);
    }
    return obj;
}

lv_obj_t * ui_text_at(lv_obj_t * parent, const char * text, const lv_font_t * font, uint32_t color, lv_align_t align,
                      int x, int y)
{
    lv_obj_t * label = lv_label_create(parent);
    lv_obj_remove_flag(label, LV_OBJ_FLAG_CLICKABLE | LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_style_text_font(label, font, 0);
    lv_obj_set_style_text_color(label, lv_color_hex(color), 0);
    lv_label_set_text(label, text);
    lv_obj_align(label, align, x, y);
    return label;
}

lv_obj_t * ui_center(lv_obj_t * parent, const char * text, const lv_font_t * font, uint32_t color, int x, int y)
{
    return ui_text_at(parent, text, font, color, LV_ALIGN_CENTER, x, y);
}

void ui_accent_gradient(lv_obj_t * obj, lv_grad_dir_t dir)
{
    lv_obj_set_style_bg_color(obj, lv_color_hex(AZURE), 0);
    lv_obj_set_style_bg_grad_color(obj, lv_color_hex(ROSE), 0);
    lv_obj_set_style_bg_grad_dir(obj, dir, 0);
}
lv_obj_t * ui_key_face(lv_obj_t * parent, const char * label, const lv_font_t * font, int x, int y, int width)
{
    lv_obj_t * cap = ui_box(parent, x, y, width, 22, 5, 0x202128);
    ui_center(cap, label, font, 0xe2e5ee, 0, 0);
    return cap;
}
