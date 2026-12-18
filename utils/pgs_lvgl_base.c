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

#define PGS_MENU_CONFIG_PATH_PREFIX "/menu/resources/config.json"

/* Share dir holding menu/ and apps/. The target installs everything under
 * /usr/share/pgs; on a PC the simulator can point PGS_SHARE_DIR at a rootfs
 * copy (e.g. the Buildroot output target) to preview real app lists. */
const char * pgs_share_dir(void)
{
    static const char * cached = NULL;

    if(cached == NULL) {
        const char * env = getenv("PGS_SHARE_DIR");
        cached           = (env && env[0]) ? env : "/usr/share/pgs";
    }
    return cached;
}

/* Full path of the menu config: share dir + suffix. A helper function
 * instead of a macro because C cannot concatenate a function call with a
 * string literal. */
static char pgs_menu_config_path_buf[512];

static const char * pgs_menu_config_path(void)
{
    snprintf(pgs_menu_config_path_buf, sizeof(pgs_menu_config_path_buf),
             "%s" PGS_MENU_CONFIG_PATH_PREFIX, pgs_share_dir());
    return pgs_menu_config_path_buf;
}

char * read_text_file(const char * path)
{
    FILE * file = fopen(path, "rb");
    long size;
    char * buffer;

    if(file == NULL) {
        return NULL;
    }

    if(fseek(file, 0, SEEK_END) != 0) {
        fclose(file);
        return NULL;
    }

    size = ftell(file);
    if(size < 0) {
        fclose(file);
        return NULL;
    }

    if(fseek(file, 0, SEEK_SET) != 0) {
        fclose(file);
        return NULL;
    }

    buffer = malloc((size_t)size + 1);
    if(buffer == NULL) {
        fclose(file);
        return NULL;
    }

    if(size > 0 && fread(buffer, 1, (size_t)size, file) != (size_t)size) {
        free(buffer);
        fclose(file);
        return NULL;
    }

    buffer[size] = '\0';
    fclose(file);

    return buffer;
}

bool write_text_file(const char * path, const char * content)
{
    FILE * file = fopen(path, "wb");

    if(file == NULL) {
        return false;
    }

    if(fputs(content, file) == EOF) {
        fclose(file);
        return false;
    }

    fclose(file);
    return true;
}

static const char * getenv_default(const char * name, const char * dflt)
{
    return getenv(name) ?: dflt;
}

static void pgs_menu_clear_current(void)
{
    char * content = NULL;
    cJSON * root = NULL;

    content = read_text_file(pgs_menu_config_path());
    if(content != NULL) {
        root = cJSON_Parse(content);
    }

    if(root == NULL) {
        root = cJSON_CreateObject();
    }
    if(root == NULL) {
        free(content);
        return;
    }

    cJSON_DeleteItemFromObject(root, "current");
    cJSON_AddStringToObject(root, "current", "");

    char * output = cJSON_Print(root);
    if(output != NULL) {
        write_text_file(pgs_menu_config_path(), output);
        cJSON_free(output);
    }

    cJSON_Delete(root);
    free(content);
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
    const char * indev_keyboard_path = getenv_default("PGS_KEYBOARD", "/dev/input/event3");
    const char * indev_mouse_path    = getenv_default("PGS_MOUSE", "/dev/input/event4");

    indev_keyboard = lv_libinput_create(LV_INDEV_TYPE_KEYPAD, indev_keyboard_path);
    if(!indev_keyboard) {
        printf("Unable to open device for keyboard on %s\n", indev_keyboard_path);
    }

    indev_mouse = lv_libinput_create(LV_INDEV_TYPE_POINTER, indev_mouse_path);
    if(!indev_mouse) {
        printf("Unable to open device for mouse on %s\n", indev_mouse_path);
    } else {
        LV_IMG_DECLARE(mouse_cursor_icon);
        lv_obj_t * cursor_obj = lv_image_create(lv_screen_active());
        lv_image_set_src(cursor_obj, &mouse_cursor_icon);
        lv_indev_set_cursor(indev_mouse, cursor_obj);
    }
#endif
}

lv_font_t * base_font_14;
lv_font_t * base_font_16;
lv_font_t * base_font_18;
lv_font_t * base_font_20;
lv_font_t * base_font_24;

/* Font file location. On target this is the installed shared dir; the
 * simulator build points PGS_FONT_PATH at a writable checkout so UI tweaks
 * can be previewed without installing. */
static const char * pgs_font_path(void)
{
    static const char * cached = NULL;

    if(cached == NULL) {
        cached = getenv_default("PGS_FONT_PATH", "/usr/share/pgs/menu/resources/OPPOSans-M.ttf");
    }
    return cached;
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
    // redirection_ttyFIQ0();

#if defined(PC_SIM) && PC_SIM
    printf("PC simulator: %s\n", name);
#else
    /* if not menu, register exit callback */
    if(strncmp(name, PGS_DBUS_MENU, sizeof(PGS_DBUS_MENU - 1))) {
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
    if(strncmp(name, PGS_DBUS_MENU, sizeof(PGS_DBUS_MENU - 1))) {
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
}

void pgs_lvgl_suspend(void)
{
    if(display == NULL) {
        return;
    }

    /* Let pending timers/flushes run once so in-flight frames complete
     * before the device below is torn down. */
    lv_timer_handler();

#if LV_USE_LINUX_DRM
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
