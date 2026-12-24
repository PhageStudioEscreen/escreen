#pragma once

#include "cJSON.h"
#include "pgs_display.h"
#include <sys/types.h>

typedef enum { PANEL_NONE, PANEL_DCS, PANEL_PWM } panel_kind_t;
typedef enum { READ_NONE, READ_CACHE, READ_HARDWARE } readback_t;
typedef struct
{
    panel_kind_t kind;
    readback_t readback;
    uint32_t max, min, rescue;
    bool dim, off;
} panel_rule_t;

typedef struct
{
    int dir;
    uint64_t device;
    uint64_t inode;
} panel_t;

panel_rule_t panel_rule(const cJSON * root, const char * model);
uint32_t panel_map(panel_rule_t rule, unsigned percent);
const char * panel_find(panel_t * panel, panel_rule_t rule);
void panel_close(panel_t * panel);
bool panel_same(const panel_t * a, const panel_t * b);
const char * panel_write(panel_t * panel, panel_rule_t rule, unsigned raw, pgs_display_t * out);
bool panel_cached(const panel_t * panel, unsigned * value);
bool panel_restore(panel_rule_t rule, unsigned raw);
