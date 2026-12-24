#include "ui/controls.h"

void ui_pairs_create(ui_pairs_t * rows, int disabled)
{
    const settings_model_t * m = &setting_ui.model;
    for(int group = 0; group < 2; group++) {
        lv_obj_t * panel = ui_box(setting_ui.body, 122, 89 * group, 402, 82, 10, PANEL);
        lv_obj_set_style_clip_corner(panel, true, 0);
        for(int i = 0; i < 2; i++) {
            int row         = 2 * group + i;
            lv_obj_t * line = ui_box(panel, 0, i * 41, 402, 41, 0, PANEL);
            rows->line[row] = line;
            if(i) rows->divider[group] = ui_box(line, 13, 0, 376, 1, 0, 0x303136);
            rows->focus[row] = NULL;
            if(disabled != UI_PAIRS_READONLY) {
                rows->focus[row] = ui_radio_focus(line, 10);
                setting_id_t key = settings_item(m, row).key;
                bool pref        = m->page == PAGE_DISPLAY || (m->page == PAGE_SOUND && row != SOUND_OUTPUT);
                if(row != disabled && (!pref || settings_can_edit(m, key)))
                    ui_clickable(line, ui_click_item, row);
                else
                    lv_obj_set_style_opa(line, LV_OPA_40, 0);
            }
            ui_text_at(line, settings_item(m, row).label, base_font_16, WHITE, LV_ALIGN_LEFT_MID, 14, 0);
        }
    }
}

void ui_pairs_focus(const ui_pairs_t * rows, int focus)
{
    if(!rows->focus[0]) return;
    for(int row = 0; row < TILE_COUNT; row++) lv_obj_update_flag(rows->focus[row], LV_OBJ_FLAG_HIDDEN, row != focus);
    for(int group = 0; group < 2; group++)
        lv_obj_update_flag(rows->divider[group], LV_OBJ_FLAG_HIDDEN, group == focus / 2);
}

lv_obj_t * ui_level_slider(lv_obj_t * line, int row, lv_event_cb_t event)
{
    const settings_model_t * m = &setting_ui.model;
    lv_obj_t * slider          = lv_slider_create(line);
    lv_obj_remove_style_all(slider);
    lv_obj_remove_flag(slider, LV_OBJ_FLAG_CLICK_FOCUSABLE | LV_OBJ_FLAG_SCROLL_ON_FOCUS);
    lv_obj_set_size(slider, UI_TRACK_WIDTH, 6);
    lv_obj_align(slider, LV_ALIGN_LEFT_MID, UI_TRACK_X, 0);
    lv_slider_set_range(slider, 0, 100 / settings_item(m, row).step);
    lv_obj_set_style_radius(slider, LV_RADIUS_CIRCLE, LV_PART_MAIN);
    lv_obj_set_style_bg_opa(slider, LV_OPA_COVER, LV_PART_INDICATOR);
    lv_obj_set_style_bg_color(slider, lv_color_hex(AZURE), LV_PART_INDICATOR);
    lv_obj_set_style_bg_grad_color(slider, lv_color_hex(ROSE), LV_PART_INDICATOR);
    lv_obj_set_style_bg_grad_dir(slider, LV_GRAD_DIR_HOR, LV_PART_INDICATOR);
    lv_obj_set_style_radius(slider, LV_RADIUS_CIRCLE, LV_PART_INDICATOR);
    lv_obj_set_style_bg_opa(slider, LV_OPA_COVER, LV_PART_KNOB);
    lv_obj_set_style_bg_color(slider, lv_color_hex(WHITE), LV_PART_KNOB);
    lv_obj_set_style_radius(slider, LV_RADIUS_CIRCLE, LV_PART_KNOB);
    lv_obj_set_style_pad_all(slider, 5, LV_PART_KNOB);
    if(event) {
        lv_obj_set_ext_click_area(slider, 14);
        lv_obj_add_event_cb(slider, event, LV_EVENT_ALL, (void *)(intptr_t)row);
    } else
        lv_obj_remove_flag(slider, LV_OBJ_FLAG_CLICKABLE);
    return slider;
}
