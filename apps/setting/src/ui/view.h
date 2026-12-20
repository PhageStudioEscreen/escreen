#pragma once

#include "pgs_modules.h"
#include "pgs_utils.h"
#include "settings_model.h"

enum {
    WHITE     = 0xf5f6fa,
    MUTED     = 0xa9adba,
    BLUE      = 0x63baff,
    PANEL     = 0x16161b,
    AZURE     = 0x6f9fe8,
    ROSE      = 0xc07098,
    CONNECTED = 0xf3b1c6,
    NO_FILL   = 0x1000000,
    BODY_Y    = 35,
    BODY_H    = 171,
    ICON_SIZE = 96
};

/* One LVGL screen per process. Controllers and providers never include this
 * header; the headless model can also have independent instances in tests. */
typedef struct
{
    settings_model_t model;
    bool dirty, replace_text;
    lv_obj_t *home, *body, *title, *status, *text_input;
    lv_obj_t *nav_keys, *enter_keys, *erase_keys, *adjust_keys;
    lv_obj_t *hint_nav, *hint_enter, *hint_back;
} settings_ui_t;

extern settings_ui_t setting_ui;

/* Custom views only require show. Supply other hooks for persistent controls,
 * text editing or incremental refreshes as needed. */
typedef struct
{
    void (*create)(lv_obj_t * root);
    void (*reset)(void);
    bool (*input)(settings_key_t key);
    bool (*text_key)(uint32_t key);
    bool (*refresh)(void);
    void (*show)(void);
} settings_view_t;

extern const settings_view_t * const setting_views[PAGE_COUNT];
void ui_footer(bool typing, bool busy);
void ui_adjust_footer(bool multiple_rows);
void ui_clickable(lv_obj_t * obj, lv_event_cb_t cb, int data);
lv_obj_t * ui_box(lv_obj_t * parent, int x, int y, int width, int height, int radius, uint32_t color);
lv_obj_t * ui_text_at(lv_obj_t * parent, const char * text, const lv_font_t * font, uint32_t color, lv_align_t align,
                      int x, int y);
lv_obj_t * ui_center(lv_obj_t * parent, const char * text, const lv_font_t * font, uint32_t color, int x, int y);
void ui_accent_gradient(lv_obj_t * obj, lv_grad_dir_t dir);
lv_obj_t * ui_key_face(lv_obj_t * parent, const char * label, const lv_font_t * font, int x, int y, int width);
void ui_chrome(lv_obj_t * root);
lv_obj_t * ui_icon(lv_obj_t * parent, int index, int cx, int cy, int pixels);
void ui_detail_icon(lv_obj_t * parent, const char * asset, int cx, int cy, int pixels);
void ui_file_icon(lv_obj_t * parent, const char * path, int cx, int cy, int pixels);
void ui_create_home(lv_obj_t * root);
void ui_show_home(void);
void ui_press_home(bool pressed);
void ui_free_icons(lv_event_t * event);
void ui_show_tiles(void);
void ui_click_item(lv_event_t * event);
void ui_click_key(lv_event_t * event);
