#pragma once

#include "pgs_utils.h"

#define INK 0x111319
#define PANEL 0x23262f
#define WHITE 0xfff9f3
#define MUTED 0xb0b4c1

typedef struct
{
    unsigned accent, selected, dim, ticks;
    unsigned canvas, panel, control;
} ui_theme_t;

const ui_theme_t * ui_theme(void);
void text_color(lv_obj_t * obj, unsigned color);
void background(lv_obj_t * obj, unsigned color);
lv_obj_t * label(lv_obj_t * parent, const char * text, const lv_font_t * font, unsigned color, int x, int y);
lv_obj_t * box(lv_obj_t * parent, int x, int y, int w, int h, int radius, unsigned color);
lv_obj_t * button(lv_obj_t * parent, int x, int y, int w, int h, unsigned color);
