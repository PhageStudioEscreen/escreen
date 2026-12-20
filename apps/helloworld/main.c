#include <unistd.h>
#include <stdlib.h>

#include "pgs_modules.h"
#include "pgs_utils.h"
#include "pgs_transition.h"
#include "audio_player.h"
#include "spectrum_view.h"

static lv_group_t * gmain;
static lv_group_t * gback;

static void exit_to_menu(lv_event_t * event)
{
    LV_UNUSED(event);
    /* The menu terminates this process on handover. Finish the audio
     * while fading to black, before asking the menu to resume. */
    audio_player_fade_out(PGS_TRANSITION_MS);
    pgs_transition_fade_out(PGS_TRANSITION_MS);
    audio_player_stop();
    pgs_cleanup();
}

static void main_key_cb(uint32_t keycode)
{

    switch(keycode) {
        case LV_KEY_LEFT:  spectrum_view_step(-1); break;
        case LV_KEY_RIGHT: spectrum_view_step(1); break;
        case LV_KEY_ESC:
            lv_indev_set_group(pgs_get_keyboard(), gback);
            pgs_backlist_hidden(false, false);
            break;
        default: break;
    }
}

static void back_key_cb(uint32_t keycode)
{
    switch(keycode) {
        case LV_KEY_ESC: lv_indev_set_group(pgs_get_keyboard(), gmain); break;
        default: break;
    }
}

static void apps_event_cb(lv_event_t * event)
{
    lv_event_code_t code = lv_event_get_code(event);

    if(code == LV_EVENT_CLICKED) {
        /* Keep the meter readable on every color change. */
        uint32_t accent = (uint32_t)rand() | 0x808080;
        lv_obj_set_style_text_color(lv_screen_active(), lv_color_hex(accent), LV_PART_MAIN);
        lv_obj_set_style_bg_color(lv_screen_active(), lv_color_hex((~accent & 0xfcfcfc) >> 2), LV_PART_MAIN);
    } else if(code == LV_EVENT_KEY) {
        main_key_cb(lv_indev_get_key(lv_indev_active()));
    }
}

int main(void)
{
    pgs_lvgl_init("helloworld");

    gmain = lv_group_create();
    gback = lv_group_create();

    pgs_backlist_init_nomenu(lv_layer_top(), gback, back_key_cb);
    LV_IMG_DECLARE(icont_menu);
    pgs_backlist_add_item("MENU", &icont_menu, exit_to_menu, NULL);

    lv_obj_set_style_text_color(lv_screen_active(), lv_color_hex(0xffffff), LV_PART_MAIN);
    lv_obj_set_style_bg_color(lv_screen_active(), lv_color_hex(0x0b101d), LV_PART_MAIN);

    lv_obj_t * ui_container = lv_obj_create(lv_screen_active());
    lv_obj_remove_style_all(ui_container);
    lv_obj_set_width(ui_container, lv_pct(100));
    lv_obj_set_height(ui_container, lv_pct(100));
    lv_obj_set_align(ui_container, LV_ALIGN_CENTER);
    lv_obj_clear_flag(ui_container, LV_OBJ_FLAG_CLICKABLE | LV_OBJ_FLAG_SCROLLABLE);

    lv_obj_t * label = lv_label_create(ui_container);
    lv_label_set_text(label, "HELLO WORLD");
    lv_obj_set_style_text_font(label, &lv_font_helveticarounded_28, LV_PART_MAIN | LV_STATE_DEFAULT);

    lv_obj_align(label, LV_ALIGN_TOP_MID, 0, 14);
    spectrum_view_create(ui_container);
    lv_obj_add_event_cb(label, apps_event_cb, LV_EVENT_CLICKED, NULL);
    lv_obj_add_event_cb(label, apps_event_cb, LV_EVENT_KEY, NULL);

    lv_group_add_obj(gmain, label);

    lv_indev_set_group(pgs_get_keyboard(), gmain);
    pgs_backlist_hidden(true, true);

    const char *mp3_list = getenv("PGS_MP3_LIST");
    if (mp3_list && *mp3_list) {
        audio_player_start_list(mp3_list);
    } else {
        const char *mp3_path = getenv("PGS_MP3_PATH");
        static char bundled[PGS_PATH_MAX];
        if (!mp3_path || !*mp3_path) {
            pgs_path_join(bundled, pgs_paths()->dir, "resources/music.mp3");
            mp3_path = bundled;
        }
        audio_player_start(mp3_path);
    }

    pgs_transition_fade_in(PGS_TRANSITION_MS);

    while(1) {
        usleep(1000 * lv_timer_handler());
    }

    return 0;
}
