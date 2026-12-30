#ifndef __PGS_APP_QUOTA_H__
#define __PGS_APP_QUOTA_H__

#include "lvgl/lvgl.h"

lv_obj_t * pgs_app_quota_init(lv_obj_t * obj, lv_group_t * group, void (*key_cb)(uint32_t keycode));

#endif
