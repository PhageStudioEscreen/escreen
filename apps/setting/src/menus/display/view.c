#include "menus/display/display.h"
#include "ui/controls.h"

static struct
{
    ui_pairs_t rows;
    lv_obj_t * dim_range;
    lv_obj_t * dim_limit;
    lv_obj_t * slider[TILE_COUNT];
    lv_obj_t * value[TILE_COUNT];
} controls;

static void status(const settings_model_t * m)
{
    lv_obj_t * label = setting_ui.status;
    lv_obj_set_style_text_color(label, lv_color_hex(m->write_failed ? 0xff928f : MUTED), 0);
    const char * dim = settings_choice(m, PAGE_DISPLAY, KEY_DISPLAY_DIM);
    const char * off = settings_choice(m, PAGE_DISPLAY, KEY_DISPLAY_TIMEOUT);
    bool dims        = display_row_enabled(m, DISPLAY_DIM_LEVEL);
    bool sleeps      = settings_number(m, KEY_DISPLAY_TIMEOUT) != DISPLAY_OFF_NEVER;
    if(m->data.preferences.notice)
        lv_label_set_text(label, m->data.preferences.notice);
    else if(m->data.display_notice && !m->write_failed)
        lv_label_set_text(label, m->data.display_notice);
    else if(m->write_failed)
        lv_label_set_text(label, "设置未保存，请重试");
    else if(m->tile == DISPLAY_DIM_LEVEL)
        lv_label_set_text_fmt(label, "变暗亮度上限 %u%% · 屏幕亮度的 %d%%",
                              display_dim_limit(display_level(m, DISPLAY_BRIGHTNESS)), DISPLAY_DIM_MAX_PERCENT);
    else if(dims && m->tile == DISPLAY_DIM_TIME && !display_time_allowed(m, DISPLAY_DIM_TIME, DISPLAY_DIM_NEVER - 1))
        lv_label_set_text_fmt(label, "%s后息屏 · 变暗时间需更早", off);
    else if(sleeps && m->tile == DISPLAY_OFF_TIME && !display_time_allowed(m, DISPLAY_OFF_TIME, 0))
        lv_label_set_text_fmt(label, "%s后变暗 · 息屏时间需更晚", dim);
    else if(dims && sleeps)
        lv_label_set_text_fmt(label, "空闲 %s后变暗 · %s后息屏", dim, off);
    else if(dims)
        lv_label_set_text_fmt(label, "空闲 %s后变暗 · 永不息屏", dim);
    else if(sleeps)
        lv_label_set_text_fmt(label, "空闲 %s后息屏", off);
    else
        lv_label_set_text(label, "屏幕常亮");
}

static void update_focus(void)
{
    const settings_model_t * m = &setting_ui.model;
    ui_pairs_focus(&controls.rows, m->tile);
    status(m);
}

static void set_dim_limit(unsigned brightness)
{
    /* Keep both tracks on the same 0–100% scale, even at 5% / 3%. */
    int width = (UI_TRACK_WIDTH * display_dim_limit(brightness) + 50) / 100;
    lv_obj_set_width(controls.dim_range, width);
    lv_obj_set_x(controls.dim_limit, UI_TRACK_X + width - 1);
}

static void set_reading(int row, unsigned value)
{
    lv_slider_set_value(controls.slider[row], value / settings_item(&setting_ui.model, row).step, LV_ANIM_OFF);
    lv_label_set_text_fmt(controls.value[row], "%u%%", value);
}

/* A drag can span many frames. Keep both readings in sync without destroying
 * the pressed widget, then send a single write when the pointer is released. */
static void slider_event(lv_event_t * event)
{
    if(setting_ui.dirty) return;
    settings_model_t * m = &setting_ui.model;
    int row              = (int)(intptr_t)lv_event_get_user_data(event);
    lv_event_code_t code = lv_event_get_code(event);
    if(code == LV_EVENT_PRESSED) {
        m->data.preferences.dragging = true;
        if(settings_select(m, row)) {
            m->write_failed = false;
            update_focus();
        }
    } else if(code == LV_EVENT_PRESS_LOST) {
        m->data.preferences.dragging = false;
        setting_ui.dirty             = true;
    } else if(code == LV_EVENT_VALUE_CHANGED || code == LV_EVENT_RELEASED) {
        settings_item_t item = settings_item(m, row);
        unsigned value       = settings_clamp_level(&item, lv_slider_get_value(controls.slider[row]) * item.step);
        if(code == LV_EVENT_RELEASED) {
            m->data.preferences.dragging = false;
            display_set_level(m, row, value);
            settings_flush(m);
            setting_ui.dirty = true;
        } else {
            set_reading(row, value);
            if(row == DISPLAY_BRIGHTNESS) {
                set_dim_limit(value);
                set_reading(DISPLAY_DIM_LEVEL, display_scaled_dim(value, m->data.dim_ratio));
            }
        }
    }
}

static void level_row(lv_obj_t * line, int row, bool enabled)
{
    const settings_model_t * m = &setting_ui.model;
    ui_box(line, UI_TRACK_X, 17, UI_TRACK_WIDTH, 6, 3, row == DISPLAY_BRIGHTNESS ? 0x3c3d49 : 0x292a34);
    if(row == DISPLAY_DIM_LEVEL) {
        controls.dim_range = ui_box(line, UI_TRACK_X, 17, 1, 6, 3, 0x484956);
        controls.dim_limit = ui_box(line, UI_TRACK_X, 14, 2, 12, 1, MUTED);
        set_dim_limit(display_level(m, DISPLAY_BRIGHTNESS));
    }
    controls.slider[row] =
        ui_level_slider(line, row, enabled && settings_can_edit(m, settings_item(m, row).key) ? slider_event : NULL);
    controls.value[row] = ui_text_at(line, "", base_font_16, WHITE, LV_ALIGN_RIGHT_MID, -14, 0);
    set_reading(row, display_level(m, row));
}

static void step_time(lv_event_t * event)
{
    int id               = (int)(intptr_t)lv_event_get_user_data(event);
    settings_model_t * m = &setting_ui.model;
    if(setting_ui.dirty || !settings_select(m, id / 2)) return;
    setting_ui.dirty = settings_input(m, id % 2 ? NAV_RIGHT : NAV_LEFT);
}

static void time_row(lv_obj_t * line, int row)
{
    const settings_model_t * m = &setting_ui.model;
    int current                = settings_number(m, settings_item(m, row).key);
    char text[16];
    ui_center(line, settings_value(m, row, text), base_font_16, WHITE, 106, 0);
    for(int i = 0; i < 2; i++) {
        bool enabled =
            settings_can_edit(m, settings_item(m, row).key) && display_next_time(m, row, i ? 1 : -1) != current;
        lv_obj_t * button = ui_box(line, 223 + 128 * i, 4, 40, 33, 8, 0x292a34);
        ui_center(button, i ? LV_SYMBOL_RIGHT : LV_SYMBOL_LEFT, &lv_font_montserrat_14, WHITE, 0, 0);
        if(enabled)
            ui_clickable(button, step_time, 2 * row + i);
        else
            lv_obj_set_style_opa(button, LV_OPA_40, 0);
    }
}

static void show(void)
{
    const settings_model_t * m = &setting_ui.model;
    ui_adjust_footer(true);
    lv_obj_t * side = ui_box(setting_ui.body, 12, 0, 102, BODY_H, 0, NO_FILL);
    ui_clickable(side, ui_click_key, NAV_BACK);
    ui_icon(side, m->home, 51, BODY_H / 2, RADIO_ICON);
    bool dim = display_row_enabled(m, DISPLAY_DIM_LEVEL);
    ui_pairs_create(&controls.rows, dim ? -1 : DISPLAY_DIM_LEVEL);
    level_row(controls.rows.line[DISPLAY_BRIGHTNESS], DISPLAY_BRIGHTNESS, true);
    time_row(controls.rows.line[DISPLAY_OFF_TIME], DISPLAY_OFF_TIME);
    level_row(controls.rows.line[DISPLAY_DIM_LEVEL], DISPLAY_DIM_LEVEL, dim);
    time_row(controls.rows.line[DISPLAY_DIM_TIME], DISPLAY_DIM_TIME);
    update_focus();
}

static bool refresh(void)
{
    return lv_obj_has_state(controls.slider[DISPLAY_BRIGHTNESS], LV_STATE_PRESSED) ||
           lv_obj_has_state(controls.slider[DISPLAY_DIM_LEVEL], LV_STATE_PRESSED);
}

const settings_view_t display_view = {.refresh = refresh, .show = show};
