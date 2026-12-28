#include "lvgl/lvgl.h"
#include <unistd.h>
#include <fcntl.h>
#include <time.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdbool.h>
#include <signal.h>
#include "cJSON.h"
#include "pgs_modules.h"
#include "pgs_utils.h"
#include "pgs_input.h"
#include "pgs_pointer.h"

static const char * getenv_default(const char * name, const char * dflt)
{
    return getenv(name) ?: dflt;
}

static void pgs_menu_clear_current(void)
{
    /* A child returning to the launcher clears the launcher's selection,
     * never the child's own configuration. */
    pgs_app_paths_t * menu = malloc(sizeof(*menu));
    if(!menu) return;
    cJSON * info = pgs_load_manifest(menu, pgs_share_dir(), PGS_DBUS_MENU);
    if(!info) {
        free(menu);
        return;
    }
    cJSON_Delete(info);
    /* Settings may just have removed this configuration. Only the launcher
     * itself may seed it on its next start. Never overwrite an invalid file. */
    char * content = pgs_read_config(menu);
    cJSON * root = content ? cJSON_ParseWithOpts(content, NULL, true) : NULL;
    free(content);
    if(!cJSON_IsObject(root)) {
        cJSON_Delete(root);
        free(menu);
        return;
    }

    cJSON_DeleteItemFromObject(root, "current");
    cJSON_AddStringToObject(root, "current", "");

    char * output = cJSON_Print(root);
    if(output != NULL) {
        pgs_write_config(menu, output);
        cJSON_free(output);
    }

    cJSON_Delete(root);
    free(menu);
}

static lv_display_t * display;
#if LV_USE_LINUX_FBDEV
static bool lv_linux_disp_init(void)
{
    const char * device = getenv_default("PGS_FBDEV_DEVICE", "/dev/fb0");
    display             = lv_linux_fbdev_create();
    if(display == NULL) {
        return false;
    }
    lv_display_set_rotation(display, LV_DISPLAY_ROTATION_90);
    lv_linux_fbdev_set_file(display, device);
    lv_display_set_default(display);
    return true;
}
#elif defined(PC_SIM) && PC_SIM
/* PC simulator: LVGL's SDL2 window driver. Keyboard/mouse come from SDL
 * itself, so the libinput init below is skipped (see lv_linux_input_init). */
static bool lv_linux_disp_init(void)
{
    display = lv_sdl_window_create(536, 240);
    if(display == NULL) {
        LV_LOG_ERROR("SDL window create failed");
        return false;
    }
    lv_display_set_default(display);
    return true;
}
#elif LV_USE_LINUX_DRM

/* Acquire the DRM card, retrying with backoff.
 *
 * The DRM master handover between two processes is NOT instantaneous: the
 * previous owner's close(fd) only starts the kernel-side master/CRTC
 * release asynchronously, so a new process that opens the card immediately
 * afterwards can still be rejected even though the old process "already
 * released" it -- this is the "second app grabs the card too fast" race.
 * Retry with a short backoff so the handover has time to complete instead
 * of silently rendering into a dead display (black screen).
 *
 * On permanent failure the display object is destroyed and NULL is
 * returned, so callers know initialization did not succeed and must not
 * make it the default display. */
static lv_display_t * lv_linux_drm_init_with_retry(const char * device)
{
    const int max_attempts = 10;
    int attempt;

    for(attempt = 0; attempt < max_attempts; attempt++) {
        lv_display_t * disp = lv_linux_drm_create();
        if(disp == NULL) {
            return NULL;
        }

        lv_display_set_rotation(disp, LV_DISPLAY_ROTATION_270);

        if(lv_linux_drm_set_file(disp, device, -1) == 0) {
            return disp;
        }

        /* Setup failed: the previous owner most likely still holds the
         * card. Tear this attempt down and retry after a short delay. */
        lv_display_delete(disp);

        usleep(50 * 1000); /* 50 ms backoff per attempt */
    }

    LV_LOG_ERROR("DRM card %s unavailable after %d attempts", device, max_attempts);
    return NULL;
}

static bool lv_linux_disp_init(void)
{
    const char * device = getenv_default("PGS_DRM_CARD", "/dev/dri/card0");

    display = lv_linux_drm_init_with_retry(device);
    if(display == NULL) {
        return false;
    }

    lv_display_set_default(display);
    return true;
}
#else
#error Unsupported configuration
#endif

static lv_indev_t * indev_keyboard;
static lv_indev_t * indev_mouse;

#if !defined(PC_SIM) || !PC_SIM
#include <sys/stat.h>

static ino_t keyboard_inode, mouse_inode;
static lv_obj_t * pointer_cursor;

/* Never delete an indev from its own read callback. Retry on a low-rate
 * LVGL timer, retaining the selected keyboard group across re-enumeration. */
static void rebind_input(lv_indev_t ** slot, ino_t * inode, lv_indev_type_t type, const char * path)
{
    struct stat st;
    ino_t current = !stat(path, &st) && S_ISCHR(st.st_mode) ? st.st_ino : 0;
    if(*slot && current == *inode) return;
    pgs_input_foreground(false);
    lv_group_t * group = *slot ? lv_indev_get_group(*slot) : NULL;
    if(*slot) {
        lv_indev_reset(*slot, NULL);
        if(*inode) lv_libinput_delete(*slot);
        else lv_indev_delete(*slot);
    }
    *slot = current ? lv_libinput_create(type, path) : NULL;
    *inode = *slot ? current : 0;
    if(!*slot) {
        /* Keep the group writable while the device is missing. */
        *slot = lv_indev_create();
        if(!*slot) return;
        lv_indev_set_type(*slot, type);
        lv_indev_enable(*slot, false);
    }
    if(type == LV_INDEV_TYPE_KEYPAD) lv_indev_set_group(*slot, group);
    else if(pointer_cursor) lv_indev_set_cursor(*slot, pointer_cursor);
}

static void refresh_input(lv_timer_t * timer)
{
    (void)timer;
    if(!display) return;
    rebind_input(&indev_keyboard, &keyboard_inode, LV_INDEV_TYPE_KEYPAD, pgs_input_keyboard_path());
    rebind_input(&indev_mouse, &mouse_inode, LV_INDEV_TYPE_POINTER, pgs_input_mouse_path());
    pgs_input_foreground(keyboard_inode && mouse_inode);
    pgs_pointer_open();
}
#endif

static void lv_linux_input_init(void)
{
    lv_group_t * g = lv_group_create();

    lv_group_set_default(g);

#if defined(PC_SIM) && PC_SIM
    /* Create LVGL indevs backed by SDL window events. SDL delivers raw X
     * events; the LVGL SDL drivers translate them. */
    indev_keyboard = lv_sdl_keyboard_create();
    if(!indev_keyboard) {
        printf("Failed to create SDL keyboard indev\n");
    }

    indev_mouse = lv_sdl_mouse_create();
    if(indev_mouse) {
        LV_IMG_DECLARE(mouse_cursor_icon);
        lv_obj_t * cursor_obj = lv_image_create(lv_screen_active());
        lv_image_set_src(cursor_obj, &mouse_cursor_icon);
        lv_indev_set_cursor(indev_mouse, cursor_obj);
    } else {
        printf("Failed to create SDL mouse indev\n");
    }

    lv_indev_t * indev_wheel = lv_sdl_mousewheel_create();
    (void)indev_wheel;
    return;
#else
    pgs_input_init();
    LV_IMG_DECLARE(mouse_cursor_icon);
    pointer_cursor = lv_image_create(lv_screen_active());
    lv_image_set_src(pointer_cursor, &mouse_cursor_icon);
    lv_obj_null_on_delete(&pointer_cursor);
    refresh_input(NULL);
    lv_timer_create(refresh_input, 1000, NULL);
#endif
}

lv_font_t * base_font_14;
lv_font_t * base_font_16;
lv_font_t * base_font_18;
lv_font_t * base_font_20;
lv_font_t * base_font_24;

static const char * pgs_font_path(void)
{
    const char * override = getenv("PGS_FONT_PATH");
    if(override && *override) return override;
    static char font[PGS_PATH_MAX];
#if defined(PC_SIM) && PC_SIM
    if(pgs_paths()->source) {
        pgs_path_join(font, pgs_share_dir(), "apps/menu/resources/OPPOSans-M.ttf");
        return font;
    }
#endif
    pgs_path_join(font, pgs_share_dir(), "fonts/OPPOSans-M.ttf");
    return font;
}

static void lv_font_init(void)
{
    const char * font_path = pgs_font_path();

    base_font_14 = lv_freetype_font_create(font_path,
                                           LV_FREETYPE_FONT_RENDER_MODE_BITMAP, 14, LV_FREETYPE_FONT_STYLE_BOLD);

    if(!base_font_14) {
        LV_LOG_ERROR("freetype font create failed.");
        base_font_14 = &lv_font_helveticarounded_14;
    }

    base_font_16 = lv_freetype_font_create(font_path,
                                           LV_FREETYPE_FONT_RENDER_MODE_BITMAP, 16, LV_FREETYPE_FONT_STYLE_BOLD);

    if(!base_font_16) {
        LV_LOG_ERROR("freetype font create failed.");
        base_font_16 = &lv_font_helveticarounded_16;
    }

    base_font_18 = lv_freetype_font_create(font_path,
                                           LV_FREETYPE_FONT_RENDER_MODE_BITMAP, 18, LV_FREETYPE_FONT_STYLE_BOLD);

    if(!base_font_18) {
        LV_LOG_ERROR("freetype font create failed.");
        base_font_18 = &lv_font_helveticarounded_18;
    }

    base_font_20 = lv_freetype_font_create(font_path,
                                           LV_FREETYPE_FONT_RENDER_MODE_BITMAP, 20, LV_FREETYPE_FONT_STYLE_BOLD);

    if(!base_font_20) {
        LV_LOG_ERROR("freetype font create failed.");
        base_font_20 = &lv_font_helveticarounded_20;
    }

    base_font_24 = lv_freetype_font_create(font_path,
                                           LV_FREETYPE_FONT_RENDER_MODE_BITMAP, 24, LV_FREETYPE_FONT_STYLE_BOLD);

    if(!base_font_24) {
        LV_LOG_ERROR("freetype font create failed.");
        base_font_24 = &lv_font_helveticarounded_24;
    }
}

static char pgs_name[128];
static char pgs_path[128];

static void redirection_ttyFIQ0(void)
{
    const char * tty_device = "/dev/ttyFIQ0";
    int fd                  = open(tty_device, O_WRONLY);
    if(fd < 0) {
        perror("Failed to open TTY");
        return;
    }
    if(dup2(fd, STDOUT_FILENO) < 0) {
        perror("Failed to redirect stdout");
        close(fd);
        return;
    }
    if(dup2(fd, STDERR_FILENO) < 0) {
        perror("Failed to redirect stderr");
        close(fd);
        return;
    }
    close(fd);

    setvbuf(stdout, NULL, _IOLBF, 0);
}

#if defined(PC_SIM) && PC_SIM
/* Standalone SDL apps have no menu process to resume. Don't touch the
 * target's menu config or wait for a D-Bus peer when closing the window. */
void pgs_cleanup_reboot(void)
{
    exit(EXIT_SUCCESS);
}

void pgs_cleanup(void)
{
    exit(EXIT_SUCCESS);
}
#else
/* The foreground application must never exit by itself (it would leave the
 * screen black, because menu stays suspended while an app is alive). Its
 * exit path must therefore hand control back to menu FIRST, so the screen
 * is never left unowned.
 *
 * The previous implementation only sent menu a "resume" States(1) message
 * and then blocked waiting to be killed, but menu's States handler only
 * latches the foreground state and broadcasts it -- it NEVER kills the
 * caller unlessStates(1) explicitly carries the caller pid, which only
 * happens on app->menu handover. On the exit path menu is already
 * suspended, nobody kills the app, and the app dies while no process owns
 * the DRM card: a permanent black screen. The kill-on-handover semantics
 * are preserved by passing getpid() below; menu then resumes and SIGKILLs
 * us, but we also re-establish our own display as a fallback so the screen
 * is restored even if that message is lost or menu is slow. */
static void pgs_exit_to_menu(void)
{
    pgs_input_foreground(false);
    /* Tell menu to come back to the foreground and kill this process.
     * getpid() makes menu SIGKILL us right after resuming. */
    pgs_dbus_method_call(PGS_DBUS_MENU_NAME, PGS_DBUS_MENU_PATH, 1, getpid());

    /* Fallback: if menu's kill never arrives (menu already gone/DBus down),
     * take the foreground back and rebuild our display so the screen is
     * at least not left black while we wait. */
    pgs_dispatch_dbus_message(PGS_LVGL_FOREGROUND);
    if(display == NULL) {
        pgs_lvgl_resume();
    }

    while(1) {
        /* keep rendering while waiting for the kill */
        lv_timer_handler();
        usleep(1000 * 100);
    }
}

void pgs_cleanup_reboot(void)
{
    pgs_exit_to_menu();
}

void pgs_cleanup(void)
{
    pgs_menu_clear_current();
    pgs_exit_to_menu();
}

static void signal_handler(int signum)
{
    pgs_cleanup();
}

static void redirection_signal(void)
{
    if(atexit(pgs_cleanup) != 0) {
        pgs_cleanup();
    }
    signal(SIGINT, signal_handler);
    signal(SIGTERM, signal_handler);
}
#endif

void pgs_lvgl_init(const char * name)
{
    if(!pgs_paths_init(name)) {
        fprintf(stderr, "Cannot resolve PGS bundle %s in %s\n", name, pgs_share_dir());
        exit(EXIT_FAILURE);
    }
    // redirection_ttyFIQ0();

#if defined(PC_SIM) && PC_SIM
    printf("PC simulator: %s\n", name);
#else
    /* if not menu, register exit callback */
    if(strcmp(name, PGS_DBUS_MENU)) {
        printf("Initialization Application %s\n", name);
        redirection_signal();
    } else {
        printf("Initialization Desktop\n");
    }
#endif

    lv_init();

    lv_memzero(pgs_name, sizeof(pgs_name));
    lv_memzero(pgs_path, sizeof(pgs_path));

    lv_snprintf(pgs_name, sizeof(pgs_name), PGS_DBUS_NAME_PREFIX "%s", name);
    lv_snprintf(pgs_path, sizeof(pgs_path), PGS_DBUS_PATH_PREFIX "%s", name);

#if !(defined(PC_SIM) && PC_SIM)
    pgs_dbus_handler_init(pgs_name, pgs_path);

    /* if not menu, make menu suspend */
    if(strcmp(name, PGS_DBUS_MENU)) {
        pgs_dbus_method_call(PGS_DBUS_MENU_NAME, PGS_DBUS_MENU_PATH, 0, 0);
        pgs_wait_become_foreground();
    }
#endif

    /* Acquire the display. If the DRM card cannot be taken (previous owner
     * still releasing it), the retry loop inside lv_linux_disp_init() covers
     * the handover window; only a true hardware/driver failure leaves us
     * without a display, in which case there is nothing to render and the
     * process must not pretend to be the foreground. */
    if(lv_linux_disp_init()) {
        lv_linux_input_init();
        lv_font_init();
    } else {
        LV_LOG_ERROR("Display initialization failed for %s", name);
    }
}

void pgs_lvgl_resume(void)
{
    /* Resume only rebuilds a display that was actually suspended (i.e.
     * destroyed by pgs_lvgl_suspend, leaving display == NULL).
     *
     * If a display is already valid, the process never released it (e.g.
     * menu wakes up after an app exits without ever having suspended its
     * own display), so tearing it down here would destroy every screen and
     * widget of the running UI -- the app/menu would come back blank. */
    if(display != NULL) {
        return;
    }

    lv_linux_disp_init();
#if !defined(PC_SIM) || !PC_SIM
    refresh_input(NULL);
#endif
}

void pgs_lvgl_suspend(void)
{
    if(display == NULL) {
        return;
    }

    pgs_input_foreground(false);
    /* Let pending timers/flushes run once so in-flight frames complete
     * before the device below is torn down. */
    lv_timer_handler();

#if LV_USE_LINUX_DRM
    pgs_pointer_close();
    /* Release the DRM device: the driver blanks the CRTC, waits for the
     * flip, drops the master lock and closes the fd, making the handover to
     * the next process deterministic instead of leaving stale hardware
     * state behind. */
    lv_linux_drm_destory(display);
#endif

    lv_display_delete(display);
    display = NULL;
}

const char * pgs_get_name(void)
{
    return pgs_name;
}

const char * pgs_get_path(void)
{
    return pgs_path;
}

lv_display_t * pgs_get_display(void)
{
    return display;
}

lv_indev_t * pgs_get_keyboard(void)
{
    return indev_keyboard;
}

lv_indev_t * pgs_get_mouse(void)
{
    return indev_mouse;
}
