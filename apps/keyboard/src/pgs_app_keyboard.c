#include <stdio.h>
#include <ctype.h>
#include <time.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/time.h>
#include <dirent.h>
#include <stdlib.h>
#include "pgs_modules.h"
#include "pgs_utils.h"
#include "pgs_startup.h"
#include "keyboard_params.h"
#include "keyboard_feed.h"
#include "pgs_app_keyboard.h"
#include "keycode_params.h"
#include "keycap_colors.h"

static lv_obj_t * ui_container;
static lv_group_t * ui_group;
static void (*ui_key_cb)(uint32_t keycode);
char keyboard_path_buffer[PATH_MAX];

struct pgs_app_keyboard keyboard_inst;

static keyboard_needs_t needs;
static bool subscribed;

static void reset_widgets(void);

static void key_event_cb(lv_event_t * event)
{
    lv_event_code_t code = lv_event_get_code(event);

    if(code == LV_EVENT_KEY) {
        if(ui_key_cb) {
            ui_key_cb(lv_indev_get_key(lv_indev_active()));
        }
    } else if(code == LV_EVENT_CLICKED) {
    }
}

static void theme_event_cb(lv_event_t * event)
{
    lv_obj_t * target    = lv_event_get_current_target(event);
    lv_event_code_t code = lv_event_get_code(event);

    if(code == LV_EVENT_CLICKED && target && lv_obj_get_user_data(target)) {
        if(!pgs_save_selection(lv_obj_get_user_data(target))) return;

        lv_obj_t * button = lv_button_create(lv_screen_active());
        lv_obj_remove_style_all(button);
        lv_obj_set_size(button, 240, 60);
        lv_obj_set_style_bg_opa(button, LV_OPA_0, LV_PART_MAIN);
        lv_obj_align(button, LV_ALIGN_CENTER, 0, 0);

        lv_obj_set_style_radius(button, 6, LV_PART_MAIN | LV_STATE_FOCUS_KEY | LV_STATE_FOCUSED);
        lv_obj_set_style_bg_color(button, lv_color_hex(0x000000), LV_PART_MAIN | LV_STATE_FOCUS_KEY | LV_STATE_FOCUSED);
        lv_obj_set_style_bg_opa(button, 255, LV_PART_MAIN | LV_STATE_FOCUS_KEY | LV_STATE_FOCUSED);
        lv_obj_set_style_outline_color(button, lv_color_hex(0x505050),
                                       LV_PART_MAIN | LV_STATE_FOCUS_KEY | LV_STATE_FOCUSED);
        lv_obj_set_style_outline_opa(button, 255, LV_PART_MAIN | LV_STATE_FOCUS_KEY | LV_STATE_FOCUSED);
        lv_obj_set_style_outline_width(button, 1, LV_PART_MAIN | LV_STATE_FOCUS_KEY | LV_STATE_FOCUSED);
        lv_obj_set_style_outline_pad(button, 0, LV_PART_MAIN | LV_STATE_FOCUS_KEY | LV_STATE_FOCUSED);

        lv_obj_t * text = lv_label_create(button);
        lv_obj_set_width(text, LV_SIZE_CONTENT);
        lv_obj_set_height(text, LV_SIZE_CONTENT);
        lv_obj_set_x(text, 20);
        lv_obj_set_y(text, 5);
        lv_obj_align(text, LV_ALIGN_CENTER, 0, 0);
        lv_label_set_text(text, "Exit to apply new theme");
        lv_obj_set_style_text_color(text, lv_color_hex(0xF0F0F0), LV_PART_MAIN | LV_STATE_DEFAULT);
        lv_obj_set_style_text_opa(text, 255, LV_PART_MAIN | LV_STATE_DEFAULT);
        lv_obj_set_style_text_font(text, base_font_16, LV_PART_MAIN | LV_STATE_DEFAULT);
        lv_label_set_long_mode(text, LV_LABEL_LONG_SCROLL_CIRCULAR);
        keyboard_feed_stop();
        pgs_cleanup_reboot();
        return;
    }
}

static char full_path[PATH_MAX];

static void theme_find(const char * dir_path)
{
    static uint16_t count = 0;
    DIR * dir;
    struct dirent * entry;
    struct stat statbuf;

    LV_IMG_DECLARE(icon_theme);

    dir = opendir(dir_path);
    if(dir == NULL) {
        return;
    }

    while((entry = readdir(dir)) != NULL) {
        pgs_startup_step();
        if(strcmp(entry->d_name, ".") == 0 || strcmp(entry->d_name, "..") == 0) {
            continue;
        }

        lv_snprintf(full_path, sizeof(full_path), "%s/%s/config.json", dir_path, entry->d_name);

        if(stat(full_path, &statbuf) == 0 && S_ISREG(statbuf.st_mode)) {
            const char * name = lv_malloc(32);
            if(name == NULL) {
                continue;
            }
            count++;
            lv_snprintf(name, 32, "%3d %s", count, entry->d_name);
            pgs_backlist_add_item(name, &icon_theme, theme_event_cb, strdup(full_path));
        }
    }

    closedir(dir);
}

lv_obj_t * pgs_app_keyboard_init(lv_obj_t * obj, lv_group_t * group, void (*key_cb)(uint32_t keycode))
{
    ui_group  = group;
    ui_key_cb = key_cb;

    ui_container = lv_obj_create(lv_screen_active());
    lv_obj_remove_style_all(ui_container);
    lv_obj_set_width(ui_container, lv_pct(100));
    lv_obj_set_height(ui_container, lv_pct(100));
    lv_obj_set_align(ui_container, LV_ALIGN_TOP_LEFT);
    lv_group_add_obj(ui_group, ui_container);
    lv_obj_add_event_cb(ui_container, key_event_cb, LV_EVENT_CLICKED, NULL);
    lv_obj_add_event_cb(ui_container, key_event_cb, LV_EVENT_KEY, NULL);
    lv_obj_clear_flag(ui_container, LV_OBJ_FLAG_CLICKABLE | LV_OBJ_FLAG_SCROLLABLE);

    char path[PGS_PATH_MAX];
    if(pgs_path_join(path, pgs_paths()->dir, "resources/themes")) theme_find(path);
    if(pgs_path_join(path, pgs_paths()->data, "themes")) theme_find(path);
    theme_find("/userdata/themes"); /* Existing external imports, never written or cleared. */

    const char * config_json        = pgs_load_selection(full_path);
    struct keyboard_params * params = keyboard_params_parse(config_json);
    if(!params) {
        lv_obj_t * label = lv_label_create(ui_container);
        lv_label_set_text_fmt(label, "Unable to parse config file\n%s", config_json);
        lv_obj_set_style_text_font(label, base_font_24, LV_PART_MAIN | LV_STATE_DEFAULT);
        lv_obj_set_align(ui_container, LV_ALIGN_CENTER);
        lv_obj_set_style_text_color(lv_screen_active(), lv_color_hex(0xffffff), LV_PART_MAIN);
        lv_obj_set_style_bg_color(lv_screen_active(), lv_color_hex(0x000000), LV_PART_MAIN);
        return ui_container;
    }

    keyboard_inst.videos = pgs_widgets_videos_create(ui_container, params->base, params->videos, params->videos_count);
    pgs_startup_step();

    keyboard_inst.gifs = pgs_widgets_gifs_create(ui_container, params->base, params->gifs, params->gifs_count);
    pgs_startup_step();

    keyboard_inst.images = pgs_widgets_images_create(ui_container, params->base, params->images, params->images_count);
    pgs_startup_step();

    keyboard_inst.labels = pgs_widgets_labels_create(ui_container, params->base, params->labels, params->labels_count);

    keyboard_inst.wpmlabel = pgs_widgets_wpmlabel_create(ui_container, params->base, params->wpmlabel);

    keyboard_inst.keyroll = pgs_widgets_keyroll_create(ui_container, params->base, params->keyroll);

    keyboard_inst.keyanim = pgs_widgets_keyanim_create(ui_container, params->base, params->keyanim);

    keyboard_inst.macro =
        pgs_widgets_macro_create(ui_container, params->base, keyboard_params_state_get(params, PGS_WIDGETS_TYPE_MACRO),
                                 keyboard_params_state_get(params, PGS_WIDGETS_TYPE_MACRO1),
                                 keyboard_params_state_get(params, PGS_WIDGETS_TYPE_MACRO2));

    keyboard_inst.layer =
        pgs_widgets_layer_create(ui_container, params->base, keyboard_params_state_get(params, PGS_WIDGETS_TYPE_LAYER));

    keyboard_inst.capslock = pgs_widgets_capslock_create(ui_container, params->base,
                                                         keyboard_params_state_get(params, PGS_WIDGETS_TYPE_CAPSLOCK));

    keyboard_inst.numlock = pgs_widgets_numlock_create(ui_container, params->base,
                                                       keyboard_params_state_get(params, PGS_WIDGETS_TYPE_NUMLOCK));

    keyboard_inst.ble1 =
        pgs_widgets_output_create(ui_container, params->base, keyboard_params_state_get(params, PGS_WIDGETS_TYPE_BLE1));

    keyboard_inst.ble2 =
        pgs_widgets_output_create(ui_container, params->base, keyboard_params_state_get(params, PGS_WIDGETS_TYPE_BLE2));

    keyboard_inst.ble3 =
        pgs_widgets_output_create(ui_container, params->base, keyboard_params_state_get(params, PGS_WIDGETS_TYPE_BLE3));

    keyboard_inst.g24 =
        pgs_widgets_output_create(ui_container, params->base, keyboard_params_state_get(params, PGS_WIDGETS_TYPE_2G4));

    keyboard_inst.usb =
        pgs_widgets_output_create(ui_container, params->base, keyboard_params_state_get(params, PGS_WIDGETS_TYPE_USB));

    keyboard_inst.scr =
        pgs_widgets_output_create(ui_container, params->base, keyboard_params_state_get(params, PGS_WIDGETS_TYPE_SCR));

    keyboard_inst.bat =
        pgs_widgets_bat_create(ui_container, params->base, keyboard_params_state_get(params, PGS_WIDGETS_TYPE_BAT));

    reset_widgets();
    const struct pgs_app_keyboard * w = &keyboard_inst;
    needs                             = (keyboard_needs_t){.battery = w->bat != NULL, .keys = w->keyroll || w->keyanim};
    if(w->macro) needs.indicators |= KEYBOARD_MACRO;
    if(w->layer) needs.indicators |= KEYBOARD_LAYER;
    if(w->capslock || w->numlock) needs.indicators |= KEYBOARD_LOCKS;
    if(w->usb || w->scr || w->ble1 || w->ble2 || w->ble3 || w->g24) needs.indicators |= KEYBOARD_OUTPUT;
    if(w->wpmlabel) needs.indicators |= KEYBOARD_WPM;
    return ui_container;
}

static void reset_live_widgets(void)
{
    if(keyboard_inst.wpmlabel) lv_label_set_text(keyboard_inst.wpmlabel->text, "N/A");
    pgs_widgets_keyroll_reset(keyboard_inst.keyroll);
    pgs_widgets_keyanim_reset(keyboard_inst.keyanim);
}

static void reset_widgets(void)
{
    pgs_widgets_macro_set_state(keyboard_inst.macro, PGS_WIDGETS_MACRO_STATE_UNKNOWN, false, false);
    pgs_widgets_layer_set_current(keyboard_inst.layer, 0xff);
    /* Unknown is neither LED off nor a measured WPM of zero. */
    if(keyboard_inst.capslock) {
        lv_obj_set_style_opa(keyboard_inst.capslock->on, LV_OPA_0, 0);
        lv_obj_set_style_opa(keyboard_inst.capslock->off, LV_OPA_0, 0);
    }
    if(keyboard_inst.numlock) {
        lv_obj_set_style_opa(keyboard_inst.numlock->on, LV_OPA_0, 0);
        lv_obj_set_style_opa(keyboard_inst.numlock->off, LV_OPA_0, 0);
    }
    pgs_widgets_output_set_state(keyboard_inst.ble1, PGS_WIDGETS_OUTPUT_STATE_UNKNOWN, false);
    pgs_widgets_output_set_state(keyboard_inst.ble2, PGS_WIDGETS_OUTPUT_STATE_UNKNOWN, false);
    pgs_widgets_output_set_state(keyboard_inst.ble3, PGS_WIDGETS_OUTPUT_STATE_UNKNOWN, false);
    pgs_widgets_output_set_state(keyboard_inst.g24, PGS_WIDGETS_OUTPUT_STATE_UNKNOWN, false);
    pgs_widgets_output_set_state(keyboard_inst.usb, PGS_WIDGETS_OUTPUT_STATE_UNKNOWN, false);
    pgs_widgets_output_set_state(keyboard_inst.scr, PGS_WIDGETS_OUTPUT_STATE_UNKNOWN, false);
    pgs_widgets_bat_set_state(keyboard_inst.bat, PGS_WIDGETS_BAT_STATE_UNKNOWN, 0);
    reset_live_widgets();
}

void pgs_app_keyboard_update(void)
{
    /* Subscribe only after startup, and retire private input before a
     * background theme can accumulate events for the next foreground. */
    if(!pgs_get_lvgl_foreground()) {
        if(subscribed) {
            keyboard_feed_stop();
            reset_widgets();
            subscribed = false;
        }
        return;
    }
    if(!subscribed) {
        if(!needs.battery && !needs.keys && !needs.indicators) return;
        static uint32_t last_failure;
        if(last_failure && lv_tick_elaps(last_failure) < 1000) return;
        if(!keyboard_feed_start(needs)) {
            last_failure = lv_tick_get();
            return;
        }
        last_failure = 0;
        subscribed   = true;
    }

    keyboard_frame_t frame;
    keyboard_feed_take(&frame);
    if(frame.reset)
        reset_widgets();
    else if(frame.reset_live)
        reset_live_widgets();
    if(frame.updated & KEYBOARD_MACRO)
        pgs_widgets_macro_set_state(keyboard_inst.macro,
                                    frame.macro < PGS_WIDGETS_MACRO_STATE_MAX ? frame.macro
                                                                              : PGS_WIDGETS_MACRO_STATE_UNKNOWN,
                                    frame.slot1, frame.slot2);
    if(frame.updated & KEYBOARD_LAYER)
        pgs_widgets_layer_set_current(keyboard_inst.layer, frame.layer < 8 ? frame.layer : 0xff);
    if(frame.updated & KEYBOARD_LOCKS) {
        pgs_widgets_capslock_set_state(keyboard_inst.capslock, frame.caps_lock);
        pgs_widgets_numlock_set_state(keyboard_inst.numlock, frame.num_lock);
    }
    if(frame.updated & KEYBOARD_OUTPUT) {
        struct pgs_widgets_output * outputs[] = {keyboard_inst.usb,  keyboard_inst.scr,  keyboard_inst.ble1,
                                                 keyboard_inst.ble2, keyboard_inst.ble3, keyboard_inst.g24};
        for(unsigned i = 0; i < sizeof(outputs) / sizeof(outputs[0]); i++) {
            unsigned state = frame.outputs[i];
            pgs_widgets_output_set_state(
                outputs[i], state < PGS_WIDGETS_OUTPUT_STATE_MAX ? state : PGS_WIDGETS_OUTPUT_STATE_UNKNOWN,
                frame.mode < PGS_WIDGETS_OUTPUT_MODE_MAX && frame.target == PGS_WIDGETS_OUTPUT_TARGET_USB + i);
        }
    }
    if(frame.updated & KEYBOARD_BATTERY) pgs_widgets_bat_set_state(keyboard_inst.bat, frame.charge, frame.level);
    if(frame.updated & KEYBOARD_WPM) pgs_widgets_wpmlabel_set_wpm(keyboard_inst.wpmlabel, frame.wpm);
    for(unsigned i = 0; i < frame.count; i++) {
        if(keyboard_inst.keyroll && keyboard_inst.keyroll->_keyroll->enable)
            pgs_widgets_keyroll_push(
                keyboard_inst.keyroll, frame.keys[i],
                keycap_color_random_with_coloration(keyboard_inst.keyroll->_keyroll->coloration)->index);
        if(keyboard_inst.keyanim && keyboard_inst.keyanim->_keyanim->enable)
            pgs_widgets_keyanim_push(keyboard_inst.keyanim, frame.keys[i]);
    }
}
