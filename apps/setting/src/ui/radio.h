#pragma once

#include "ui/view.h"

enum { RADIO_ICON = 74, RADIO_MAX_STEPS = 5 };
typedef struct
{
    lv_obj_t *btn, *focus, *spinner;
} ui_scan_t;

lv_obj_t * ui_radio_focus(lv_obj_t * parent, int radius);
/* Use a negative settings_id when there is no adjacent gear button. */
void ui_radio_power(bool enabled, int focus, int power_id, int settings_id);
void ui_radio_switch(lv_obj_t * parent, bool enabled, int height, int x, int y);
lv_obj_t * ui_radio_spinner_create(lv_obj_t * parent, int size);
void ui_radio_heading_icon(const char * heading, const char * name, const char * caption, uint32_t color,
                           const char * asset);
void ui_radio_heading(const char * heading, const char * name, const char * caption, uint32_t color);
lv_obj_t * ui_radio_single_line_input(lv_obj_t * parent, int width, int height, const lv_font_t * font);

bool ui_radio_text_key(uint32_t key, bool ipv4);

/* Common 2x2 manual IP editor. Each menu keeps its own selection IDs. */
typedef struct
{
    int first_id, focus;
    bool editing, manual;
    lv_event_cb_t changed;
} ui_ipv4_grid_t;

void ui_ipv4_field(const ui_ipv4_grid_t * grid, int field, const char * label, const char * value);
void ui_ip_confirm_discard(int selected);

extern const char ui_network_check_note[];
extern const char ui_network_offline[];
void ui_network_status(const char * text, uint32_t color);
void ui_network_result(network_ping_state_t state);

void ui_scan_create(ui_scan_t * scan, lv_obj_t * root);
void ui_scan_reset(ui_scan_t * scan, bool scanning);
void ui_scan_show(ui_scan_t * scan, bool scanning, bool focused, const char * summary);
void ui_steps_create(const char * const * labels, unsigned count);
bool ui_steps_update(unsigned step, uint32_t elapsed, uint32_t duration, const char * message, const char * note);
