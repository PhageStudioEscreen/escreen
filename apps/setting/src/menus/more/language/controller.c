#include "settings_model.h"

#include <stdio.h>
#include <time.h>

const char * clock_zone_id(unsigned zone)
{
    static const char * const ids[] = {"Etc/UTC", "Asia/Shanghai", "Asia/Tokyo"};
    return zone < ZONE_COUNT ? ids[zone] : NULL;
}

const char * clock_zone_name(unsigned zone)
{
    static const char * const labels[] = {"UTC", "上海", "东京"};
    return zone < ZONE_COUNT ? labels[zone] : "未匹配";
}

const char * clock_language(const clock_info_t * info)
{
    if(info->mode == CLOCK_PROBING) return "正在读取";
    return info->desktop == LANGUAGE_ZH ? "简体中文" : info->desktop == LANGUAGE_EN ? "English" : "未知";
}

const char * clock_process(const clock_info_t * info)
{
    if(info->mode == CLOCK_PROBING) return "正在读取";
    return info->ntpd == OBS_YES ? "运行中" : info->ntpd == OBS_NO ? "未检测到" : "未知";
}

bool clock_text(const clock_info_t * info, unsigned zone, int64_t instant, bool twelve, char text[40])
{
    if(zone >= ZONE_COUNT || !info->available[zone] || instant < 0 || instant > 253402300799LL) return false;
    int64_t local = instant + info->offset[zone];
    time_t t      = (time_t)local;
    struct tm tm;
    if((int64_t)t != local || !gmtime_r(&t, &tm) || tm.tm_year > 8099) return false;
    int hour = twelve ? (tm.tm_hour + 11) % 12 + 1 : tm.tm_hour;
    int n = snprintf(text, 40, "%04d-%02d-%02d  %02d:%02d:%02d%s", tm.tm_year + 1900, tm.tm_mon + 1, tm.tm_mday, hour,
                     tm.tm_min, tm.tm_sec, twelve ? (tm.tm_hour < 12 ? " AM" : " PM") : "");
    return n > 0 && n < 40;
}

static settings_item_t item(const settings_model_t * m, int row)
{
    static const char * const labels[] = {"桌面语言", "校时服务", "系统时区", "时制预览"};
    const clock_info_t * info          = &m->data.clock;
    const char * value                 = row == CLOCK_LANGUAGE  ? clock_language(info)
                                         : row == CLOCK_NETWORK ? clock_process(info)
                                         : row == CLOCK_ZONE
                                             ? (info->mode == CLOCK_PROBING ? "正在读取" : clock_zone_name(info->local_zone))
                                         : m->clock.twelve ? "12 小时制"
                                                           : "24 小时制";
    return (settings_item_t){.kind = ITEM_INFO, .label = labels[row], .options = {value}};
}

static void enter(settings_model_t * m)
{
    /* The isolated demo deliberately straddles New Year in Tokyo. */
    m->clock             = (clock_page_t){.instant = m->backend->stage ? (int64_t)time(NULL) : INT64_C(1798731000)};
    m->data.request_info = true;
}

static bool select_row(settings_model_t * m, int row)
{
    if(row < 0 || row >= TILE_COUNT || m->clock.detail) return false;
    m->tile = row;
    return true;
}

static bool input(settings_model_t * m, settings_key_t key)
{
    if(key == NAV_SCAN) {
        m->data.request_info = true;
        return true;
    }
    if(key == NAV_BACK) {
        if(!m->clock.detail) return false;
        m->clock.detail = false;
        return true;
    }
    if(m->clock.detail) {
        if(m->tile == CLOCK_ZONE && (key == NAV_ENTER || key == NAV_RIGHT || key == NAV_LEFT))
            m->clock.twelve = !m->clock.twelve;
        else if(key == NAV_ENTER || key == NAV_LEFT)
            m->clock.detail = false;
        return true;
    }
    if(key == NAV_ENTER || key == NAV_RIGHT) {
        if(m->tile == CLOCK_FORMAT)
            m->clock.twelve = !m->clock.twelve;
        else
            m->clock.detail = true;
    } else if(key == NAV_LEFT && m->tile == CLOCK_FORMAT)
        m->clock.twelve = !m->clock.twelve;
    else if(key == NAV_UP || key == NAV_DOWN)
        m->tile = settings_cycle(m->tile, TILE_COUNT, key == NAV_UP ? -1 : 1);
    return true;
}

static bool tick(settings_model_t * m, uint32_t elapsed)
{
    /* Wall time is a display value only. Neither jumps nor date rollovers
     * drive the monotonic timers used for input, networking or inactivity. */
    int64_t old = m->clock.instant;
    if(m->backend->stage)
        m->clock.instant = (int64_t)time(NULL);
    else {
        uint64_t total = (uint64_t)m->clock.elapsed + elapsed;
        m->clock.instant += total / 1000;
        m->clock.elapsed = total % 1000;
    }
    return old != m->clock.instant || m->data.info_changed;
}

const settings_controller_t clock_controller = {
    .enter = enter, .select = select_row, .input = input, .tick = tick, .item = item};
