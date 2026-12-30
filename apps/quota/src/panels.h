#pragma once

#include "lvgl/lvgl.h"
#include "source.h"

lv_obj_t * quota_box(lv_obj_t * parent, int x, int y, int w, int h, int radius, int color);
lv_obj_t * quota_label(lv_obj_t * parent, const char * text, const lv_font_t * font, int color, lv_align_t align, int x,
                       int y);
void editor_open(bool work, void (*refresh)(void));
void editor_draw(lv_obj_t * parent);
void editor_move(int direction);
void editor_adjust(int direction);
const char * editor_save(void);
void usage_speed(char * text, size_t n, const quota_window_t * w);
void points_text(char * text, size_t n, int hundredths);
void glance_draw(lv_obj_t * parent, const quota_result_t * data, bool demo, const char * notice, int notice_color);
void glance_tick(time_t now);
