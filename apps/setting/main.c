#include <unistd.h>

#include "pgs_modules.h"
#include "pgs_utils.h"
#include "pgs_startup.h"
#include "pgs_transition.h"
#include "pgs_app_setting.h"
#include "ui/view.h"
#include "menus/audio/feedback/feedback.h"

static lv_group_t * gmain;
static lv_group_t * gback;

static bool exiting, exit_anyway;
static uint32_t exit_start;

/* Keep the platform header and its LVGL dependencies out of the audio worker. */
bool feedback_in_foreground(void)
{
    return pgs_get_lvgl_foreground() != 0;
}

static void menu_click(lv_event_t * event)
{
    (void)event;
    settings_model_t * m = &setting_ui.model;
    settings_flush(m);
    exiting    = true;
    exit_start = lv_tick_get();
}

static void check_exit(void)
{
    if(!exiting) return;
    settings_model_t * m = &setting_ui.model;
    bool busy            = m->data.preferences.busy || m->data.playback_busy;
    if(!exit_anyway && (busy || m->data.preferences.failed)) {
        if(busy && lv_tick_elaps(exit_start) < 3000) return;
        exiting     = false;
        exit_anyway = true;
        lv_label_set_text(setting_ui.status, "结果待确认 · 返回核对或再选 MENU 退出");
        return;
    }
    backup_close(m);
    ota_close(m);
    proxy_close(m);
    clock_close(m);
    feedback_close();
    pgs_transition_fade_out(PGS_TRANSITION_MS);
    if(m->bt.backend && m->bt.backend->close) m->bt.backend->close(&m->bt.state);
    if(m->wifi.backend && m->wifi.backend->close) m->wifi.backend->close(&m->wifi.state);
    if(m->backend->close) m->backend->close(&m->data);
    pgs_cleanup();
}

static void main_key_cb(uint32_t keycode)
{

    switch(keycode) {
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

int main(void)
{
    pgs_startup_begin("setting");

    gmain = lv_group_create();
    gback = lv_group_create();

    lv_obj_set_style_text_color(lv_screen_active(), lv_color_hex(0xffffff), LV_PART_MAIN);
    lv_obj_set_style_bg_color(lv_screen_active(), lv_color_hex(0x000000), LV_PART_MAIN);

    pgs_backlist_init_nomenu(lv_layer_top(), gback, back_key_cb);
    LV_IMG_DECLARE(icont_menu);
    pgs_backlist_add_item("MENU", &icont_menu, menu_click, NULL);
    pgs_app_setting_init(lv_screen_active(), gmain, main_key_cb);

    pgs_backlist_hidden(true, true);

    pgs_startup_ready(gmain, PGS_TRANSITION_MS);

    int foreground = pgs_get_lvgl_foreground();
    while(1) {
        int active = pgs_get_lvgl_foreground();
        if((active == 0) != setting_ui.model.data.audio_suspended) {
            audio_foreground(&setting_ui.model, active != 0);
            if(setting_ui.model.page == PAGE_SOUND || setting_ui.model.page == PAGE_MICROPHONE) setting_ui.dirty = true;
        }
        if(active && !foreground) settings_refresh(&setting_ui.model);
        settings_bt_t * bt = &setting_ui.model.bt;
        if(bt->backend && bt->backend->foreground) bt->backend->foreground(&bt->state, active != 0);
        if(!active && bt->backend && bt->state.status != BT_INTERACTIVE) {
            bt->scan_on_ready = false;
            if(bt->confirm) {
                bt->confirm = bt->accept = false;
                setting_ui.dirty         = true;
            }
            if(bt->state.flow.op == BT_SCANNING || bt->state.flow.count) bt->backend->cancel(&bt->state);
        }
        foreground = active;
        if(setting_ui.model.page != PAGE_HOME) {
            exiting     = false;
            exit_anyway = false;
        }
        pgs_app_setting_update();
        check_exit();
        usleep(1000 * lv_timer_handler());
    }

    return 0;
}
