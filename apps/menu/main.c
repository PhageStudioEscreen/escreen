#include <unistd.h>
#include <stdio.h>
#include <stdlib.h>
#include <unistd.h>
#include <sys/reboot.h>
#include <linux/reboot.h>
#include <sys/syscall.h>

#include "pgs_modules.h"
#include "pgs_utils.h"
#include "pgs_foreground.h"
#include "pgs_transition.h"
#include "pgs_preview.h"
#include "menu.h"
#include "launch.h"

static lv_group_t * gmain;
static lv_group_t * gback;

static void reboot_event_cb(lv_event_t * event)
{
    lv_event_code_t code = lv_event_get_code(event);

    if(code == LV_EVENT_CLICKED) {
#if(defined(PC_SIM) && PC_SIM)
        /* PC simulator: never issue the reboot syscall here - it would
         * fail with EPERM as a normal user (leaving a permanent black
         * overlay) or, if run privileged, reboot the host itself. */
        (void)event;
        printf("sim: REBOOT requested - ignored on the PC simulator\n");
        fflush(stdout);
#else
        /* Fade to black before the reboot syscall so the screen does not
         * hard-cut while the system goes down. */
        pgs_transition_fade_out(PGS_TRANSITION_MS);
        syscall(SYS_reboot, LINUX_REBOOT_MAGIC1, LINUX_REBOOT_MAGIC2, LINUX_REBOOT_CMD_RESTART, NULL);
#endif
    }
}

static void fastboot_event_cb(lv_event_t * event)
{
    lv_event_code_t code = lv_event_get_code(event);

    if(code == LV_EVENT_CLICKED) {
#if(defined(PC_SIM) && PC_SIM)
        (void)event;
        printf("sim: LOADER requested - ignored on the PC simulator\n");
        fflush(stdout);
#else
        pgs_transition_fade_out(PGS_TRANSITION_MS);
        syscall(SYS_reboot, LINUX_REBOOT_MAGIC1, LINUX_REBOOT_MAGIC2, LINUX_REBOOT_CMD_RESTART2, "loader");
#endif
    }
}

static void menu_key_cb(uint32_t keycode)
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
    pgs_lvgl_init(PGS_DBUS_MENU);
    pgs_preview_open();

    gmain = lv_group_create();
    gback = lv_group_create();
    pgs_apps_menu_init(lv_screen_active(), gmain, menu_key_cb);
    pgs_backlist_init_nomenu(lv_layer_top(), gback, back_key_cb);

    LV_IMG_DECLARE(icont_reboot);
    pgs_backlist_add_item("REBOOT", &icont_reboot, reboot_event_cb, NULL);

    LV_IMG_DECLARE(icont_fastboot);
    pgs_backlist_add_item("LOADER", &icont_fastboot, fastboot_event_cb, NULL);

    lv_indev_set_group(pgs_get_keyboard(), gmain);
    pgs_backlist_hidden(true, true);

    /* Boot / first foreground: reveal the desktop from black. */
    pgs_transition_fade_in(PGS_TRANSITION_MS);

#if !defined(PC_SIM) || !PC_SIM
    menu_launch_init();
    pgs_foreground_ready();
#endif
    while(1) {
#if !defined(PC_SIM) || !PC_SIM
        char app[101];
        int launch = menu_launch_poll(pgs_get_lvgl_foreground(), app);
        if(launch < 0) {
            usleep(10000);
            continue;
        }
        if(launch > 0) {
            char name[128], path[128];
            snprintf(name, sizeof(name), PGS_DBUS_NAME_PREFIX "%s", app);
            snprintf(path, sizeof(path), PGS_DBUS_PATH_PREFIX "%s", app);
            /* BoardDuet launches must also reach full black before DRM
             * handover, just like a physical click in the carousel. */
            pgs_transition_fade_out(PGS_TRANSITION_MS);
            pgs_lvgl_suspend();
            pgs_dbus_method_call(name, path, 1, getpid());
            for(;;) sleep(1);
        }
#endif
        if(1 == pgs_get_lvgl_foreground()) {
            usleep(1000 * lv_timer_handler());
        } else {
            pgs_wait_become_foreground();
            pgs_lvgl_resume();
            pgs_preview_open();
            /* Coming back from an app that faded out to black: fade the
             * desktop back in instead of hard-cutting from black. */
            pgs_transition_fade_in(PGS_TRANSITION_MS);
        }
    }

    return 0;
}
