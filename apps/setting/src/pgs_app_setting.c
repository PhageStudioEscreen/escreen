#include "pgs_app_setting.h"
#include "ui/view.h"

settings_ui_t setting_ui;
static void (*show_backlist)(uint32_t);
static uint32_t last_tick;
static const settings_view_t * rendered;

static void input(settings_key_t key)
{
    const settings_view_t * view = setting_views[setting_ui.model.page];
    if(view && view->input(key)) return;
    if(!settings_input(&setting_ui.model, key)) {
        if(show_backlist) show_backlist(LV_KEY_ESC);
        return;
    }
    /* Rebuild only after the input callback has returned. In particular, a
     * pointer click must not delete its own LVGL target mid-dispatch. */
    setting_ui.dirty = true;
}

void ui_click_item(lv_event_t * event)
{
    /* A keyboard event in the same dispatch may have changed the view.
     * Never interpret a stale row number as a detail-page action. */
    if(!setting_ui.dirty && settings_select(&setting_ui.model, (int)(intptr_t)lv_event_get_user_data(event)))
        input(NAV_ENTER);
}

void ui_click_key(lv_event_t * event)
{
    if(!setting_ui.dirty) input((settings_key_t)(intptr_t)lv_event_get_user_data(event));
}

static void key_event(lv_event_t * event)
{
    /* LVGL sends both KEY and CLICKED for Enter. Activate on release. */
    lv_event_code_t code = lv_event_get_code(event);
    if(code == LV_EVENT_CLICKED) {
        input(NAV_ENTER);
    } else if(code == LV_EVENT_PRESSED && setting_ui.model.page == PAGE_HOME) {
        ui_press_home(true);
    } else if(code == LV_EVENT_RELEASED && setting_ui.model.page == PAGE_HOME) {
        ui_press_home(false);
    } else if(code == LV_EVENT_KEY) {
        uint32_t key                 = lv_event_get_key(event);
        const settings_view_t * view = setting_views[setting_ui.model.page];
        if(view && view->text_key(key)) return;
        switch(key) {
            case LV_KEY_LEFT: input(NAV_LEFT); break;
            case LV_KEY_RIGHT: input(NAV_RIGHT); break;
            case LV_KEY_UP: input(NAV_UP); break;
            case LV_KEY_DOWN: input(NAV_DOWN); break;
            case LV_KEY_ESC: input(NAV_BACK); break;
            case 'r':
            case 'R': input(NAV_SCAN); break;
            default: break;
        }
    }
}

lv_obj_t * pgs_app_setting_init(lv_obj_t * parent, lv_group_t * group, void (*key_cb)(uint32_t))
{
    settings_init(&setting_ui.model);
    last_tick       = lv_tick_get();
    show_backlist   = key_cb;
    lv_obj_t * root = ui_box(parent, 0, 0, 536, 240, 0, NO_FILL);
    lv_obj_center(root);
    lv_group_add_obj(group, root);
    lv_obj_add_event_cb(root, key_event, LV_EVENT_KEY, NULL);
    lv_obj_add_event_cb(root, key_event, LV_EVENT_PRESSED, NULL);
    lv_obj_add_event_cb(root, key_event, LV_EVENT_RELEASED, NULL);
    lv_obj_add_event_cb(root, key_event, LV_EVENT_CLICKED, NULL);
    lv_obj_add_event_cb(root, ui_free_icons, LV_EVENT_DELETE, NULL);
    ui_chrome(root);
    rendered = NULL;
    for(int i = 0; i < PAGE_COUNT; i++) {
        if(setting_views[i] && setting_views[i]->create) setting_views[i]->create(root);
    }
    ui_create_home(root);
    setting_ui.body  = ui_box(root, 0, BODY_Y, 536, BODY_H, 0, NO_FILL);
    setting_ui.dirty = true;
    pgs_app_setting_update();
    return root;
}

void pgs_app_setting_update(void)
{
    uint32_t now = lv_tick_get();
    bool changed = settings_tick(&setting_ui.model, now - last_tick);
    last_tick    = now;
    if(!setting_ui.dirty && !changed) return;
    /* Only a backend update can reuse the existing view. Input may have
     * switched pages, in which case reset the old view before deleting it. */
    if(!setting_ui.dirty && rendered && rendered->refresh()) return;
    setting_ui.dirty = false;
    bool at_home     = setting_ui.model.page == PAGE_HOME;
    lv_obj_update_flag(setting_ui.home, LV_OBJ_FLAG_HIDDEN, !at_home);
    lv_obj_update_flag(setting_ui.body, LV_OBJ_FLAG_HIDDEN, at_home);
    if(rendered && rendered->reset) rendered->reset();
    rendered                = setting_views[setting_ui.model.page];
    setting_ui.text_input   = NULL;
    setting_ui.replace_text = false;
    ui_footer(false, false);
    lv_obj_clean(setting_ui.body);
    lv_obj_set_style_text_font(setting_ui.status, base_font_14, 0);
    lv_obj_set_style_text_color(setting_ui.status, lv_color_hex(MUTED), 0);
    lv_obj_align(setting_ui.status, LV_ALIGN_RIGHT_MID, 0, 0);
    lv_label_set_text(setting_ui.hint_nav, setting_ui.model.editing ? "调整" : "选择");
    lv_label_set_text(setting_ui.hint_back, setting_ui.model.editing ? "取消" : "返回");
    if(at_home) {
        ui_show_home();
        return;
    }
    lv_label_set_text_fmt(setting_ui.title, "设置  /  %s", settings_pages[setting_ui.model.page]->title);
    if(rendered)
        rendered->show();
    else
        ui_show_tiles();
}
