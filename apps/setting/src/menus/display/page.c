#include "settings_model.h"
#include "display.h"
#include "brightness/option.h"
#include "dim/option.h"
#include "dim_level/option.h"
#include "timeout/option.h"

static const char * summary(const settings_model_t * m, char scratch[SETTINGS_SUMMARY_SIZE])
{
    return settings_percent(settings_number(m, KEY_DISPLAY_BRIGHTNESS), scratch);
}

bool display_row_enabled(const settings_model_t * m, int row)
{
    if(row < 0 || row >= TILE_COUNT) return false;
    return row != DISPLAY_DIM_LEVEL || settings_number(m, KEY_DISPLAY_DIM) != DISPLAY_DIM_NEVER;
}

bool display_time_allowed(const settings_model_t * m, int row, unsigned preset)
{
    unsigned dim = settings_number(m, KEY_DISPLAY_DIM);
    unsigned off = settings_number(m, KEY_DISPLAY_TIMEOUT);
    if(row == DISPLAY_DIM_TIME)
        dim = preset;
    else if(row == DISPLAY_OFF_TIME)
        off = preset;
    else
        return false;
    if(dim > dim_option.maximum || off > timeout_option.maximum) return false;
    /* Both deadlines are measured from the last input. Zero means never. */
    unsigned dim_seconds = dim_times[dim].seconds;
    unsigned off_seconds = off_times[off].seconds;
    return !dim_seconds || !off_seconds || dim_seconds < off_seconds;
}

int display_next_time(const settings_model_t * m, int row, int direction)
{
    bool dim    = row == DISPLAY_DIM_TIME;
    int current = settings_number(m, dim ? KEY_DISPLAY_DIM : KEY_DISPLAY_TIMEOUT);
    int last    = dim ? DISPLAY_DIM_NEVER : DISPLAY_OFF_NEVER;
    /* Skip conflicts without changing the other timer. Stop at each end
     * rather than jumping straight from the shortest interval to never. */
    if(direction != -1 && direction != 1) return current;
    for(int i = current + direction; i >= 0 && i <= last; i += direction)
        if(display_time_allowed(m, row, i)) return i;
    return current;
}

static void resolve(const settings_model_t * m, settings_item_t * item)
{
    if(item->key == KEY_DISPLAY_DIM_LEVEL)
        item->maximum =
            display_dim_limit(settings_clamp_level(&brightness_option, settings_number(m, KEY_DISPLAY_BRIGHTNESS)));
}

unsigned display_level(const settings_model_t * m, int row)
{
    settings_item_t item = settings_item(m, row);
    return settings_clamp_level(&item, settings_number(m, item.key));
}

static void enter(settings_model_t * m)
{
    m->tile = DISPLAY_BRIGHTNESS;
}

static bool select_item(settings_model_t * m, int row)
{
    if(!display_row_enabled(m, row)) return false;
    m->tile = row;
    return true;
}

static bool write_value(settings_model_t * m, setting_id_t key, unsigned value)
{
    m->write_failed = value != settings_number(m, key) && !m->backend->write(&m->data, key, value);
    return !m->write_failed;
}

bool display_set_level(settings_model_t * m, int row, unsigned value)
{
    if(m->page != PAGE_DISPLAY || (row != DISPLAY_BRIGHTNESS && row != DISPLAY_DIM_LEVEL) || !select_item(m, row))
        return false;
    settings_item_t item = settings_item(m, row);
    value                = settings_clamp_level(&item, value);
    value                = ((value + item.step / 2) / item.step) * item.step;
    return write_value(m, item.key, value);
}

static bool input(settings_model_t * m, settings_key_t key)
{
    if(key == NAV_BACK) return false;
    if(key == NAV_UP || key == NAV_DOWN) {
        do {
            m->tile = settings_cycle(m->tile, TILE_COUNT, key == NAV_UP ? -1 : 1);
        } while(!display_row_enabled(m, m->tile));
    } else if(key == NAV_LEFT || key == NAV_RIGHT) {
        int direction        = key == NAV_LEFT ? -1 : 1;
        settings_item_t item = settings_item(m, m->tile);
        if(item.kind == ITEM_LEVEL) {
            int value = (int)display_level(m, m->tile) + direction * item.step;
            display_set_level(m, m->tile, value < 0 ? 0 : value);
        } else
            write_value(m, item.key, display_next_time(m, m->tile, direction));
    }
    return true;
}

static const settings_controller_t controller = {.enter = enter, .select = select_item, .input = input};

const settings_page_def_t display_page = {
    .title      = "显示",
    .icon       = "brightness",
    .summary    = summary,
    .items      = {[DISPLAY_BRIGHTNESS] = &brightness_option,
                   [DISPLAY_OFF_TIME]   = &timeout_option,
                   [DISPLAY_DIM_LEVEL]  = &dim_level_option,
                   [DISPLAY_DIM_TIME]   = &dim_option},
    .resolve    = resolve,
    .controller = &controller,
};
