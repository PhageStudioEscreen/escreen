#pragma once

#include <stddef.h>
#include "backend/settings_backend.h"

typedef enum {
    PAGE_HOME,
#define CATEGORY(id, name) PAGE_##id,
#define SUBPAGE CATEGORY
#include "menus/registry.def"
#undef SUBPAGE
#undef CATEGORY
    PAGE_COUNT
} settings_page_t;

enum {
    HOME_COLUMNS          = 5,
    TILE_COUNT            = 4,
    PAGE_ITEM_CAPACITY    = 6,
    CHOICE_LIMIT          = 4,
    SETTINGS_SUMMARY_SIZE = 64,
    HOME_COUNT            = 0
#define CATEGORY(id, name) +1
#define SUBPAGE(id, name)
#include "menus/registry.def"
#undef SUBPAGE
#undef CATEGORY
};

typedef enum { NAV_LEFT, NAV_RIGHT, NAV_UP, NAV_DOWN, NAV_ENTER, NAV_BACK, NAV_SCAN } settings_key_t;
typedef enum { ITEM_INFO, ITEM_LINK, ITEM_TOGGLE, ITEM_CHOICE, ITEM_LEVEL, ITEM_DURATION, ITEM_ACTION } item_kind_t;

/* Keep a timer's label and effective delay in the same preset. The longer
 * lists live out of line, so ordinary menu items stay small. */
typedef struct
{
    uint16_t seconds; /* 0 = never */
    const char * label;
} settings_duration_t;

typedef struct
{
    const char * label;
    item_kind_t kind;
    setting_id_t key;
    settings_page_t target;
    union
    {
        const char * options[CHOICE_LIMIT];
        const settings_duration_t * durations; /* ITEM_DURATION, indexed from 0 to maximum */
    };
    uint8_t minimum, maximum, step;
} settings_item_t;

typedef struct settings_model settings_model_t;
/* Ordinary pages need no hooks. A custom controller owns its navigation,
 * and returns false on Back to return to the parent menu or home.
 * init and tick are optional for pages backed by the ordinary data snapshot. */
typedef struct
{
    void (*init)(settings_model_t *);
    void (*enter)(settings_model_t *);
    bool (*select)(settings_model_t *, int index);
    bool (*input)(settings_model_t *, settings_key_t key);
    bool (*tick)(settings_model_t *, uint32_t elapsed_ms);
    /* Optional, for read-only rows whose identity changes between tabs. */
    settings_item_t (*item)(const settings_model_t *, int index);
} settings_controller_t;

typedef struct
{
    const char *title, *icon;
    const settings_item_t * items[PAGE_ITEM_CAPACITY];
    /* Optional display order of stable item IDs, shared by touch and keys. */
    const uint8_t * order;
    /* Ordinary pages use the 2x2 grid unless they specify a vertical list. */
    uint8_t list_rows;
    const char * (*summary)(const settings_model_t *, char scratch[SETTINGS_SUMMARY_SIZE]);
    const char * (*status)(const settings_model_t *, char scratch[SETTINGS_SUMMARY_SIZE]);
    void (*resolve)(const settings_model_t *, settings_item_t *);
    const settings_controller_t * controller;
} settings_page_def_t;

extern const settings_page_def_t * const settings_pages[PAGE_COUNT];
extern const settings_page_t settings_home[HOME_COUNT];

/* A page can narrow a level's range without rewriting the stored preference. */
static inline unsigned settings_clamp_level(const settings_item_t * item, unsigned value)
{
    if(value < item->minimum) return item->minimum;
    if(value > item->maximum) return item->maximum;
    return value;
}

static inline int settings_cycle(int index, int count, int step)
{
    return (index + step + count) % count;
}
