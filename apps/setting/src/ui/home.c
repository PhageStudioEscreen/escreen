#include "ui/view.h"
#include "pgs_startup.h"

#include <stdio.h>
#include <string.h>

static lv_obj_t * cards[HOME_COUNT];
static lv_obj_t * battery_alert;
static const lv_image_dsc_t * icons[HOME_COUNT];
static int shown_home;
static const lv_image_dsc_t * detail_image;
static char detail_path[PGS_PATH_MAX];

/* Decode the Figma exports once. Scale the transparent icon and its dark
 * plate together, around the center, like the menu launcher. */
static lv_obj_t * icon_plate(lv_obj_t * parent, int index, int cx, int cy, int pixels, const lv_image_dsc_t * image)
{
    lv_obj_t * plate = ui_box(parent, cx - ICON_SIZE / 2, cy - ICON_SIZE / 2, ICON_SIZE, ICON_SIZE, 12, 0x101418);
    lv_obj_set_style_bg_opa(plate, 166, 0);
    lv_obj_set_style_transform_pivot_x(plate, ICON_SIZE / 2, 0);
    lv_obj_set_style_transform_pivot_y(plate, ICON_SIZE / 2, 0);
    lv_obj_set_style_transform_scale(plate, (pixels * 256 + 48) / ICON_SIZE, 0);
    if(image) {
        lv_obj_t * img = lv_image_create(plate);
        lv_image_set_src(img, image);
        lv_obj_remove_flag(img, LV_OBJ_FLAG_CLICKABLE);
        lv_obj_center(img);
    } else {
        ui_center(plate, settings_pages[settings_home[index]]->title, base_font_20, WHITE, 0, 0);
    }
    return plate;
}

lv_obj_t * ui_icon(lv_obj_t * parent, int index, int cx, int cy, int pixels)
{
    return icon_plate(parent, index, cx, cy, pixels, icons[index]);
}

static void release_detail_icon(void)
{
    if(detail_image) {
        lv_image_cache_drop(detail_image);
        pgs_libpng_free(detail_image);
    }
    detail_image   = NULL;
    detail_path[0] = 0;
}

/* The previous body is gone before the next detail is built. Cache one
 * decoded 96x96 image (36 KiB) for both peripheral and application icons. */
void ui_file_icon(lv_obj_t * parent, const char * path, int cx, int cy, int pixels)
{
    if(path && *path && strcmp(path, detail_path)) {
        release_detail_icon();
        int len = snprintf(detail_path, sizeof(detail_path), "%s", path);
        if(len > 0 && (size_t)len < sizeof(detail_path)) detail_image = pgs_libpng_decode(path);
        if(detail_image && (detail_image->header.w != ICON_SIZE || detail_image->header.h != ICON_SIZE))
            release_detail_icon();
    }
    int index = setting_ui.model.home;
    icon_plate(parent, index, cx, cy, pixels, path && *path && detail_image ? detail_image : icons[index]);
}

void ui_detail_icon(lv_obj_t * parent, const char * asset, int cx, int cy, int pixels)
{
    char name[256], path[PGS_PATH_MAX];
    int len = asset ? snprintf(name, sizeof(name), "resources/icons/%s", asset) : 0;
    bool ok = len > 0 && (size_t)len < sizeof(name) && pgs_path_join(path, pgs_paths()->dir, name);
    ui_file_icon(parent, ok ? path : NULL, cx, cy, pixels);
}

static void home_scale(void * obj, int32_t scale)
{
    lv_obj_set_style_transform_scale(obj, scale, 0);
    lv_obj_set_style_opa(obj, 166 + (scale - 171) * 89 / 32, 0);
}

static void animate_card(lv_obj_t * card, int scale, unsigned duration)
{
    lv_anim_delete(card, home_scale);
    lv_anim_t a;
    lv_anim_init(&a);
    lv_anim_set_var(&a, card);
    lv_anim_set_exec_cb(&a, home_scale);
    lv_anim_set_values(&a, lv_obj_get_style_transform_scale_x(card, 0), scale);
    lv_anim_set_duration(&a, duration);
    lv_anim_set_path_cb(&a, lv_anim_path_ease_out);
    lv_anim_start(&a);
}

void ui_create_home(lv_obj_t * root)
{
    char name[256], path[PGS_PATH_MAX];
    setting_ui.home = ui_box(root, 0, BODY_Y, 536, BODY_H, 0, NO_FILL);
    for(int i = 0; i < HOME_COUNT; i++) {
        const char * icon = settings_pages[settings_home[i]]->icon;
        /* A menu can reuse a bundled icon from a subdirectory. */
        int len  = snprintf(name, sizeof(name),
                           strchr(icon, '/') ? "resources/icons/%s" : "resources/icons/settings-%s.png", icon);
        bool ok  = len > 0 && (size_t)len < sizeof(name) && pgs_path_join(path, pgs_paths()->dir, name);
        icons[i] = ok ? pgs_libpng_decode(path) : NULL;
        int x    = 60 + 104 * (i % HOME_COLUMNS);
        int y    = 41 + 88 * (i / HOME_COLUMNS);
        cards[i] = ui_icon(setting_ui.home, i, x, y, 64);
        if(settings_home[i] == PAGE_BATTERY) {
            battery_alert = ui_box(cards[i], 68, 6, 22, 22, 11, 0xff928f);
            ui_center(battery_alert, "!", base_font_16, PANEL, 0, 0);
        }
        home_scale(cards[i], i == setting_ui.model.home ? 203 : 171);
        ui_clickable(cards[i], ui_click_item, i);
        pgs_startup_step();
    }
    shown_home = setting_ui.model.home;
}

void ui_show_home(void)
{
    lv_obj_update_flag(battery_alert, LV_OBJ_FLAG_HIDDEN, !battery_warning_active(&setting_ui.model));
    if(shown_home != setting_ui.model.home) {
        animate_card(cards[shown_home], 171, 180);
        animate_card(cards[setting_ui.model.home], 203, 180);
        shown_home = setting_ui.model.home;
    }
    lv_label_set_text(setting_ui.title, "设置");
    char scratch[SETTINGS_SUMMARY_SIZE];
    lv_label_set_text_fmt(setting_ui.status, "%s · %s", settings_pages[settings_home[setting_ui.model.home]]->title,
                          settings_summary(&setting_ui.model, scratch));
    lv_label_set_text(setting_ui.hint_enter, "进入");
}

void ui_press_home(bool pressed)
{
    animate_card(cards[setting_ui.model.home], pressed ? 176 : 203, pressed ? 80 : 150);
}

void ui_free_icons(lv_event_t * event)
{
    LV_UNUSED(event);
    release_detail_icon();
    for(int i = 0; i < HOME_COUNT; i++) {
        pgs_libpng_free(icons[i]);
        icons[i] = NULL;
    }
}
