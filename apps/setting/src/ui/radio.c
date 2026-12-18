#include "ui/radio.h"

/* Paint behind the content so focus never shifts the text or hit area. */
lv_obj_t * ui_radio_focus(lv_obj_t * parent, int radius)
{
    lv_obj_t * frame = ui_box(parent, 0, 0, lv_pct(100), lv_pct(100), radius, AZURE);
    ui_accent_gradient(frame, LV_GRAD_DIR_HOR);
    lv_obj_set_style_pad_all(frame, 1, 0);
    lv_obj_t * fill = ui_box(frame, 0, 0, lv_pct(100), lv_pct(100), radius - 1, 0x202534);
    lv_obj_set_style_bg_grad_color(fill, lv_color_hex(0x2a1e29), 0);
    lv_obj_set_style_bg_grad_dir(fill, LV_GRAD_DIR_HOR, 0);
    return frame;
}

/* Rounded-square thumb echoes the launcher icons, also at the smaller
 * size used by the automatic join action. */
void ui_radio_switch(lv_obj_t * parent, bool enabled, int height, int x, int y)
{
    int inset        = height / 8;
    int thumb        = height - 2 * inset;
    lv_obj_t * track = ui_box(parent, 0, 0, 2 * height, height, height / 3, enabled ? AZURE : 0x393942);
    lv_obj_align(track, LV_ALIGN_CENTER, x, y);
    if(enabled) ui_accent_gradient(track, LV_GRAD_DIR_HOR);
    ui_box(track, inset + (enabled ? height : 0), inset, thumb, thumb, height / 3 - inset, enabled ? WHITE : MUTED);
}

void ui_radio_power(bool enabled, int focus, int power_id, int settings_id)
{
    bool with_gear  = settings_id >= 0;
    lv_obj_t * side = ui_box(setting_ui.body, 12, 0, 102, BODY_H, 14, NO_FILL);
    ui_clickable(side, ui_click_item, power_id);
    lv_obj_t * logo = ui_icon(side, setting_ui.model.home, 51, 62, focus == power_id ? 80 : RADIO_ICON);
    if(!enabled) lv_obj_set_style_opa(logo, LV_OPA_50, 0);

    /* Center the whole control row under the icon. Keep the gear's hit
     * area independent of the power switch, even when the radio is off. */
    lv_obj_t * control = ui_box(side, with_gear ? 4 : 21, 114, 60, 34, 11, NO_FILL);
    if(focus == power_id) ui_radio_focus(control, 11);
    ui_radio_switch(control, enabled, 26, 0, 0);
    if(with_gear) {
        lv_obj_t * gear = ui_box(side, 66, 114, 34, 34, 10, NO_FILL);
        if(focus == settings_id) ui_radio_focus(gear, 10);
        ui_clickable(gear, ui_click_item, settings_id);
        ui_center(gear, LV_SYMBOL_SETTINGS, &lv_font_montserrat_18, focus == settings_id ? WHITE : 0xc4c6d0, 0, 0);
    }
}

static void rotate_arc(void * obj, int32_t angle)
{
    lv_arc_set_rotation(obj, angle);
}

lv_obj_t * ui_radio_spinner_create(lv_obj_t * parent, int size)
{
    lv_obj_t * obj = lv_arc_create(parent);
    lv_obj_remove_style_all(obj);
    lv_obj_remove_flag(obj, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_set_size(obj, size, size);
    lv_obj_set_style_arc_width(obj, 2, LV_PART_MAIN);
    lv_obj_set_style_arc_width(obj, 2, LV_PART_INDICATOR);
    lv_obj_set_style_arc_color(obj, lv_color_hex(0x383545), LV_PART_MAIN);
    lv_obj_set_style_arc_color(obj, lv_color_hex(CONNECTED), LV_PART_INDICATOR);
    lv_obj_set_style_arc_rounded(obj, true, LV_PART_INDICATOR);
    /* Rotate one fixed-length arc instead of growing and shrinking it. */
    lv_arc_set_bg_angles(obj, 0, 360);
    lv_arc_set_angles(obj, 0, 110);
    lv_anim_t a;
    lv_anim_init(&a);
    lv_anim_set_var(&a, obj);
    lv_anim_set_exec_cb(&a, rotate_arc);
    lv_anim_set_values(&a, 0, 360);
    lv_anim_set_duration(&a, 750);
    lv_anim_set_repeat_count(&a, LV_ANIM_REPEAT_INFINITE);
    lv_anim_start(&a);
    return obj;
}

void ui_radio_heading(const char * heading, const char * name, const char * caption, uint32_t color)
{
    ui_radio_heading_icon(heading, name, caption, color, NULL);
}

void ui_radio_heading_icon(const char * heading, const char * name, const char * caption, uint32_t color,
                           const char * asset)
{
    lv_label_set_text(setting_ui.title, heading);
    lv_label_set_text(setting_ui.status, name);
    lv_obj_set_style_text_font(setting_ui.status, base_font_18, 0);
    lv_obj_set_style_text_color(setting_ui.status, lv_color_hex(WHITE), 0);
    lv_obj_t * side = ui_box(setting_ui.body, 12, 0, 102, BODY_H, 0, NO_FILL);
    ui_clickable(side, ui_click_key, NAV_BACK);
    ui_detail_icon(side, asset, 51, 66, RADIO_ICON);
    ui_center(side, caption, base_font_14, color, 0, 41);
}

/* The root keeps keyboard focus. Only the active editor receives text keys. */
lv_obj_t * ui_radio_single_line_input(lv_obj_t * parent, int width, int height, const lv_font_t * font)
{
    lv_obj_t * field = lv_textarea_create(parent);
    lv_obj_remove_style_all(field);
    lv_obj_remove_flag(field, LV_OBJ_FLAG_CLICK_FOCUSABLE);
    lv_textarea_set_one_line(field, true);
    lv_obj_set_size(field, width, height);
    lv_obj_set_scrollbar_mode(field, LV_SCROLLBAR_MODE_OFF);
    lv_obj_set_style_pad_hor(field, 3, 0);
    lv_obj_set_style_text_font(field, font, 0);
    lv_obj_set_style_text_color(field, lv_color_hex(WHITE), 0);
    lv_obj_set_style_border_side(field, LV_BORDER_SIDE_LEFT, LV_PART_CURSOR);
    lv_obj_set_style_border_width(field, 2, LV_PART_CURSOR);
    lv_obj_set_style_border_color(field, lv_color_hex(CONNECTED), LV_PART_CURSOR);
    lv_obj_set_style_anim_duration(field, 500, LV_PART_CURSOR);
    return field;
}

void ui_scan_create(ui_scan_t * scan, lv_obj_t * root)
{
    scan->spinner = NULL;
    scan->btn     = ui_box(root, 452, 2, 72, 30, 8, NO_FILL);
    lv_obj_add_flag(scan->btn, LV_OBJ_FLAG_HIDDEN);
    ui_clickable(scan->btn, ui_click_key, NAV_SCAN);
    scan->focus = ui_radio_focus(scan->btn, 8);
    ui_key_face(scan->btn, "R", base_font_14, 5, 4, 26);
    ui_text_at(scan->btn, "刷新", base_font_14, 0xe2e5ee, LV_ALIGN_LEFT_MID, 37, 0);
}

void ui_scan_reset(ui_scan_t * scan, bool scanning)
{
    lv_obj_add_flag(scan->btn, LV_OBJ_FLAG_HIDDEN);
    if(scan->spinner && !scanning) {
        lv_obj_delete(scan->spinner);
        scan->spinner = NULL;
    }
}

void ui_scan_show(ui_scan_t * scan, bool scanning, bool focused, const char * summary)
{
    if(scanning) {
        lv_label_set_text(setting_ui.status, "正在扫描");
        lv_label_set_text(setting_ui.hint_back, "取消");
        if(!scan->spinner) {
            scan->spinner = ui_radio_spinner_create(lv_obj_get_parent(setting_ui.status), 16);
            lv_obj_align(scan->spinner, LV_ALIGN_RIGHT_MID, -65, 0);
        }
    } else {
        lv_label_set_text(setting_ui.status, summary);
        lv_obj_align(setting_ui.status, LV_ALIGN_RIGHT_MID, -80, 0);
        lv_obj_remove_flag(scan->btn, LV_OBJ_FLAG_HIDDEN);
        lv_obj_update_flag(scan->focus, LV_OBJ_FLAG_HIDDEN, !focused);
    }
}
