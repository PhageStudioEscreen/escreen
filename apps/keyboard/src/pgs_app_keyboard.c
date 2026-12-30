#include <stdio.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>
#include <stdlib.h>
#include "pgs_modules.h"
#include "pgs_utils.h"
#include "pgs_startup.h"
#include "keyboard_params.h"
#include "keyboard_feed.h"
#include "pgs_app_keyboard.h"
#include "keycode_params.h"
#include "keycap_colors.h"
#include "theme_picker.h"

char keyboard_path_buffer[PATH_MAX];

struct pgs_app_keyboard keyboard_inst;

static lv_obj_t * theme_root;
static keyboard_needs_t needs;
static bool subscribed;

static void reset_widgets(void);

static void input_cb(lv_event_t * event)
{
    lv_indev_t * input = lv_indev_active();
    if(lv_event_get_code(event) == LV_EVENT_KEY) {
        uint32_t key = lv_event_get_key(event);
        /* Like Settings, confirm on CLICKED, not on both press and release. */
        if(key == LV_KEY_ENTER) return;
        if(key != LV_KEY_ESC && key != LV_KEY_UP && key != LV_KEY_DOWN && key != LV_KEY_LEFT && key != LV_KEY_RIGHT)
            return;
        if(input) lv_indev_wait_release(input);
        theme_picker_key(key);
    } else if(input && lv_indev_get_type(input) == LV_INDEV_TYPE_POINTER)
        theme_picker_open();
    else
        theme_picker_key(LV_KEY_ENTER);
}

static bool available(const char * base, const char * relative)
{
    char path[PGS_PATH_MAX];
    if(base && relative[0] != '/') {
        if(!pgs_path_join(path, base, relative)) return false;
        relative = path;
    }
    struct stat st;
    return !lstat(relative, &st) && S_ISREG(st.st_mode) && st.st_size > 0 && !access(relative, R_OK);
}

struct keyboard_params * keyboard_theme_load(const char * config)
{
    if(!config || !*config || !available(NULL, config)) return NULL;
    struct keyboard_params * p = keyboard_params_parse(config);
    if(!p) return NULL;
    /* Do not commit a broken selection. Validate only enabled resources
     * used at startup; optional per-key animations may be sparse. */
    bool visible = (p->keyroll && p->keyroll->enable) || (p->keyanim && p->keyanim->enable) ||
                   (p->wpmlabel && p->wpmlabel->enable);
    for(unsigned i = 0; i < p->states_count; ++i) visible |= p->states[i].enable;
    for(unsigned i = 0; i < p->labels_count; ++i) visible |= p->labels[i].enable;
    for(unsigned i = 0; i < p->images_count; ++i) {
        if(!p->images[i].enable) continue;
        if(!available(p->base, p->images[i].path)) goto invalid;
        visible = true;
    }
    for(unsigned i = 0; i < p->videos_count; ++i) {
        if(!p->videos[i].enable) continue;
        if(!available(p->base, p->videos[i].paths[0])) goto invalid;
        visible = true;
    }
    for(unsigned i = 0; i < p->gifs_count; ++i) {
        if(!p->gifs[i].enable) continue;
        if(!available(p->base, p->gifs[i].path)) goto invalid;
        visible = true;
    }
    if(p->keyanim && p->keyanim->enable) {
        for(unsigned i = 0; i < p->keyanim->waitcount; ++i) {
            const struct pgs_widgets_params_waitanim * w = &p->keyanim->waitanims[i];
            if(w->enable && !available(p->base, w->path)) goto invalid;
        }
    }
    if(visible) return p;
invalid:
    keyboard_params_delete(p);
    return NULL;
}

static bool selected_file_missing(void)
{
    char * value = pgs_read_config(pgs_paths());
    if(!value) return false;
    value[strcspn(value, "\r\n")] = 0;
    char file[PGS_PATH_MAX];
    bool valid = false;
    if(!strncmp(value, "app:", 4))
        valid = pgs_path_join(file, pgs_paths()->dir, value + 4);
    else if(!strncmp(value, "data:", 5))
        valid = pgs_path_join(file, pgs_paths()->data, value + 5);
    else if(!strncmp(value, "/userdata/", 10))
        valid = pgs_path_join(file, "/userdata", value + 10);
    free(value);
    struct stat st;
    return !valid || lstat(file, &st) || !S_ISREG(st.st_mode) || access(file, R_OK);
}

void pgs_app_keyboard_init(lv_obj_t * obj, lv_group_t * group)
{
    char current[PGS_PATH_MAX];
    const char * warning = selected_file_missing() ? "找不到上次的主题，已临时使用默认主题" : NULL;
    struct keyboard_params * params = keyboard_theme_load(pgs_load_selection(current));
    if(!params) {
        warning = "主题配置或素材异常，已临时使用默认主题";
        if(pgs_path_join(current, pgs_paths()->dir, "resources/themes/default/config.json"))
            params = keyboard_theme_load(current);
    }
    if(params)
        keyboard_theme_create(obj, params, false);
    else {
        current[0] = 0;
        warning    = "主题无法加载，请选择其他主题";
    }
    lv_obj_t * surface = lv_obj_create(obj);
    lv_obj_remove_style_all(surface);
    lv_obj_set_size(surface, lv_pct(100), lv_pct(100));
    lv_obj_remove_flag(surface, LV_OBJ_FLAG_SCROLLABLE);
    lv_group_add_obj(group, surface);
    lv_obj_add_event_cb(surface, input_cb, LV_EVENT_KEY, NULL);
    lv_obj_add_event_cb(surface, input_cb, LV_EVENT_CLICKED, NULL);
    theme_picker_init(theme_root, current, warning);
}

void keyboard_theme_create(lv_obj_t * parent, struct keyboard_params * params, bool preview)
{
    lv_obj_t * ui_container = lv_obj_create(parent);
    theme_root              = ui_container;
    lv_obj_remove_style_all(ui_container);
    lv_obj_set_size(ui_container, lv_pct(100), lv_pct(100));
    lv_obj_remove_flag(ui_container, LV_OBJ_FLAG_CLICKABLE | LV_OBJ_FLAG_SCROLLABLE);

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
    if(preview) {
        /* Illustrative keycaps only. Never use live keystrokes in a cache. */
        pgs_widgets_bat_set_state(keyboard_inst.bat, PGS_WIDGETS_BAT_STATE_IDLE, 80);
        pgs_widgets_layer_set_current(keyboard_inst.layer, 0);
        pgs_widgets_wpmlabel_set_wpm(keyboard_inst.wpmlabel, 0);
        if(keyboard_inst.keyroll) {
            pgs_widgets_keyroll_push(keyboard_inst.keyroll, KC_A, 1);
            lv_timer_handler();
            lv_tick_inc(240);
            lv_timer_handler();
            pgs_widgets_keyroll_push(keyboard_inst.keyroll, KC_B, 2);
        }
        return;
    }
    const struct pgs_app_keyboard * w = &keyboard_inst;
    needs                             = (keyboard_needs_t){.battery = w->bat != NULL, .keys = w->keyroll || w->keyanim};
    if(w->macro) needs.indicators |= KEYBOARD_MACRO;
    if(w->layer) needs.indicators |= KEYBOARD_LAYER;
    if(w->capslock || w->numlock) needs.indicators |= KEYBOARD_LOCKS;
    if(w->usb || w->scr || w->ble1 || w->ble2 || w->ble3 || w->g24) needs.indicators |= KEYBOARD_OUTPUT;
    if(w->wpmlabel) needs.indicators |= KEYBOARD_WPM;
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

/* Keep the paused theme available while transitioning, including when
 * low memory prevents capturing a frame and the menu fades in place. */
static void pause_theme(bool paused)
{
    static bool media_paused;
    if(!theme_root) return;
    bool hidden = paused && !theme_picker_transitioning();
    if(lv_obj_has_flag(theme_root, LV_OBJ_FLAG_HIDDEN) != hidden)
        lv_obj_update_flag(theme_root, LV_OBJ_FLAG_HIDDEN, hidden);
    if(media_paused == paused) return;
    media_paused                       = paused;
    lv_ffmpeg_player_cmd_t cmd         = paused ? LV_FFMPEG_PLAYER_CMD_PAUSE : LV_FFMPEG_PLAYER_CMD_RESUME;
    struct pgs_widgets_videos * videos = keyboard_inst.videos;
    if(videos) {
        for(unsigned i = 0; i < videos->count; ++i)
            if(videos->videos[i] && lv_image_get_src(videos->videos[i]))
                lv_ffmpeg_player_set_cmd(videos->videos[i], cmd);
    }
    struct pgs_widgets_keyanim * anim = keyboard_inst.keyanim;
    if(anim && anim->waitanims) {
        for(unsigned i = 0; i < anim->waitcount; ++i)
            if(anim->waitanims[i] && lv_image_get_src(anim->waitanims[i]))
                lv_ffmpeg_player_set_cmd(anim->waitanims[i], cmd);
    }
    struct pgs_widgets_gifs * gifs = keyboard_inst.gifs;
    if(gifs) {
        for(unsigned i = 0; i < gifs->count; ++i) {
            if(!gifs->gifs[i] || !lv_gif_is_loaded(gifs->gifs[i])) continue;
            if(paused)
                lv_gif_pause(gifs->gifs[i]);
            else
                lv_gif_resume(gifs->gifs[i]);
        }
    }
}

void pgs_app_keyboard_update(void)
{
    bool suspended = theme_picker_tick() || !pgs_get_lvgl_foreground();
    pause_theme(suspended);
    /* Subscribe only after startup, and retire private input before a
     * background theme can accumulate events for the next foreground. */
    if(suspended) {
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
