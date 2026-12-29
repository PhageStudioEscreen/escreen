#include "settings_model.h"
#include <stdio.h>
#include "level/option.h"
#include "charging/option.h"
#include "warning/option.h"
#include "saver/option.h"

int battery_level(const settings_model_t * m)
{
    int value = settings_number(m, KEY_BATTERY_LEVEL);
    if(!m->data.battery.level_reported || value > 100) return -1;
    if(m->battery_internal || !value) return value;
    /* Avoid showing a precise percentage or implying a full charge. */
    if(value < 10) return 10;
    return (value + 5) / 10 * 10;
}

const char * battery_level_text(const settings_model_t * m, char scratch[16])
{
    int level = battery_level(m);
    if(level < 0) return "暂无数据";
    if(m->battery_internal) return settings_percent(level, scratch);
    if(settings_number(m, KEY_BATTERY_LEVEL) < 10) return "不足 10%";
    if(level == 100) return "90% 以上";
    snprintf(scratch, 16, "约 %d%%", level);
    return scratch;
}

const char * battery_charge_text(const settings_model_t * m)
{
    switch(settings_number(m, KEY_BATTERY_CHARGING)) {
        case CHARGE_ACTIVE: return "充电中";
        case CHARGE_IDLE: return "未充电";
        case CHARGE_FULL: return m->battery_internal ? "已充满" : "未充电";
        default: return "状态未知";
    }
}

bool battery_warning_active(const settings_model_t * m)
{
    unsigned preset = settings_number(m, KEY_BATTERY_WARNING);
    int level       = battery_level(m);
    return m->battery_internal && settings_number(m, KEY_BATTERY_CHARGING) == CHARGE_IDLE && preset > 0 &&
           preset <= BATTERY_WARNING_MAX && level >= 0 && level <= (int)preset * BATTERY_WARNING_STEP;
}

static const char * summary(const settings_model_t * m, char scratch[SETTINGS_SUMMARY_SIZE])
{
    char level[16];
    const char * state = battery_warning_active(m) ? "电量低" : battery_charge_text(m);
    snprintf(scratch, SETTINGS_SUMMARY_SIZE, "%s · %s · %s", m->battery_internal ? "内置" : "共享",
             battery_level_text(m, level), state);
    return scratch;
}

static void enter(settings_model_t * m)
{
    m->tile = m->battery_internal ? BATTERY_WARNING : BATTERY_READ_ONLY;
}

static bool select_item(settings_model_t * m, int row)
{
    if(!m->battery_internal || (row != BATTERY_WARNING && row != BATTERY_SAVER)) return false;
    m->tile = row;
    return true;
}

static bool apply(settings_model_t * m, setting_id_t key, uint8_t value)
{
    m->write_failed =
        value != settings_number(m, key) && (!m->backend->write || !m->backend->write(&m->data, key, value));
    return !m->write_failed;
}

bool battery_set_warning(settings_model_t * m, int preset)
{
    if(m->page != PAGE_BATTERY || preset < 0 || preset > BATTERY_WARNING_MAX || !select_item(m, BATTERY_WARNING))
        return false;
    return apply(m, KEY_BATTERY_WARNING, preset);
}

static bool input(settings_model_t * m, settings_key_t key)
{
    if(key == NAV_BACK) return false;
    if(!m->battery_internal || key == NAV_SCAN) return true;
    if(key == NAV_UP || key == NAV_DOWN) {
        select_item(m, m->tile == BATTERY_WARNING ? BATTERY_SAVER : BATTERY_WARNING);
    } else if(m->tile == BATTERY_WARNING) {
        int preset = settings_number(m, KEY_BATTERY_WARNING);
        if(key == NAV_ENTER)
            battery_set_warning(m, settings_cycle(preset, BATTERY_WARNING_MAX + 1, 1));
        else
            battery_set_warning(m, preset + (key == NAV_LEFT ? -1 : 1));
    } else if(m->tile == BATTERY_SAVER) {
        bool enabled = settings_number(m, KEY_BATTERY_SAVER);
        apply(m, KEY_BATTERY_SAVER, key == NAV_ENTER ? !enabled : key == NAV_RIGHT);
    }
    return true;
}

static const settings_controller_t controller = {.enter = enter, .select = select_item, .input = input};

const settings_page_def_t battery_page = {
    .title      = "电池",
    .icon       = "battery",
    .summary    = summary,
    .items      = {[BATTERY_LEVEL]    = &level_option,
                   [BATTERY_CHARGING] = &charging_option,
                   [BATTERY_WARNING]  = &warning_option,
                   [BATTERY_SAVER]    = &saver_option},
    .controller = &controller,
};
