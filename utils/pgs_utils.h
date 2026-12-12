#ifndef __PGS_UTILS_H__
#define __PGS_UTILS_H__

#include "lvgl/lvgl.h"

#define PGS_DBUS_NAME_PREFIX "com.pgsapp."
#define PGS_DBUS_PATH_PREFIX "/com/pgsapp/"

#define PGS_DBUS_MENU "menu"
#define PGS_DBUS_MENU_NAME PGS_DBUS_NAME_PREFIX PGS_DBUS_MENU
#define PGS_DBUS_MENU_PATH PGS_DBUS_PATH_PREFIX PGS_DBUS_MENU

LV_FONT_DECLARE(lv_font_helveticarounded_8);
LV_FONT_DECLARE(lv_font_helveticarounded_10);
LV_FONT_DECLARE(lv_font_helveticarounded_12);
LV_FONT_DECLARE(lv_font_helveticarounded_14);
LV_FONT_DECLARE(lv_font_helveticarounded_16);
LV_FONT_DECLARE(lv_font_helveticarounded_18);
LV_FONT_DECLARE(lv_font_helveticarounded_20);
LV_FONT_DECLARE(lv_font_helveticarounded_22);
LV_FONT_DECLARE(lv_font_helveticarounded_24);
LV_FONT_DECLARE(lv_font_helveticarounded_26);
LV_FONT_DECLARE(lv_font_helveticarounded_28);
LV_FONT_DECLARE(lv_font_helveticarounded_30);
LV_FONT_DECLARE(lv_font_helveticarounded_32);

extern lv_font_t * base_font_14;
extern lv_font_t * base_font_16;
extern lv_font_t * base_font_18;
extern lv_font_t * base_font_20;
extern lv_font_t * base_font_24;

char * read_text_file(const char * path);
bool write_text_file(const char * path, const char * content);

/* Share dir holding menu/ and apps/: /usr/share/pgs on target; overridable
 * with PGS_SHARE_DIR for the PC simulator build. */
const char * pgs_share_dir(void);

void pgs_lvgl_init(const char * name);
const char * pgs_get_name(void);
const char * pgs_get_path(void);
lv_display_t * pgs_get_display(void);
lv_indev_t * pgs_get_keyboard(void);
lv_indev_t * pgs_get_mouse(void);
void pgs_lvgl_resume(void);
void pgs_lvgl_suspend(void);
void pgs_cleanup(void);
void pgs_cleanup_reboot(void);

#endif
