#include "settings_model.h"

#include <stdio.h>
#include <time.h>

const unsigned clock_order[ZONE_COUNT] = {ZONE_SHANGHAI, ZONE_TOKYO, ZONE_UTC};

const char * clock_zone_id(unsigned zone)
{
    static const char * const ids[] = {"Etc/UTC", "Asia/Shanghai", "Asia/Tokyo"};
    return zone < ZONE_COUNT ? ids[zone] : NULL;
}

const char * clock_zone_name(unsigned zone)
{
    static const char * const labels[] = {"UTC", "北京 / 上海", "东京"};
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
    static const char * const labels[] = {"桌面语言", "校时服务", "时区", "24 小时制"};
    const clock_info_t * info          = &m->data.clock;
    const char * value                 = row == CLOCK_LANGUAGE  ? clock_language(info)
                                         : row == CLOCK_NETWORK ? clock_process(info)
                                         : row == CLOCK_ZONE
                                             ? (info->mode == CLOCK_PROBING ? "正在读取" : clock_zone_name(clock_effective(m)))
                                         : !m->clock.known ? "未知"
                                         : m->clock.twelve ? "关闭"
                                                           : "开启";
    return (settings_item_t){.kind = ITEM_INFO, .label = labels[row], .options = {value}};
}

static void enter(settings_model_t * m)
{
    /* One instant for all rows. The simulator straddles New Year in Tokyo. */
    m->clock =
        (clock_page_t){.instant = m->backend->stage ? (int64_t)time(NULL) : INT64_C(1798731000), .zone = ZONE_UNKNOWN};
    clock_reload(m);
}

static bool select_row(settings_model_t * m, int row)
{
    clock_page_t * c = &m->clock;
    if(c->operation == CLOCK_WRITING || c->operation == CLOCK_VERIFYING) return false;
    if(c->detail) {
        if(m->tile != CLOCK_ZONE || row < CLOCK_CHOICE || row >= CLOCK_CHOICE + ZONE_COUNT || c->job) return false;
        c->zone = clock_order[row - CLOCK_CHOICE];
        if(c->known) c->notice = NULL;
        return true;
    }
    if(row < 0 || row >= TILE_COUNT || (c->edit && row != c->edit)) return false;
    m->tile = row;
    return true;
}

static bool input(settings_model_t * m, settings_key_t key)
{
    clock_page_t * c = &m->clock;
    if(c->operation == CLOCK_WRITING || c->operation == CLOCK_VERIFYING) return true;
    if(key == NAV_SCAN) {
        clock_reload(m);
        return true;
    }
    if(key == NAV_BACK) {
        if(!c->detail && !c->edit) return false;
        c->detail = false;
        c->edit   = 0;
        c->check  = CLOCK_NORMAL;
        if(c->known) c->notice = NULL;
        return true;
    }
    if(c->detail) {
        if(m->tile != CLOCK_ZONE) {
            if(key == NAV_ENTER || key == NAV_LEFT) c->detail = false;
            return true;
        }
        if(c->job) return true;
        if(key == NAV_ENTER) {
            if(clock_writable(m))
                clock_commit(m);
            else
                clock_reload(m);
        } else {
            int i = 0;
            while(i < ZONE_COUNT && clock_order[i] != c->zone) i++;
            select_row(m, CLOCK_CHOICE + settings_cycle(i, ZONE_COUNT, key == NAV_UP || key == NAV_LEFT ? -1 : 1));
        }
        return true;
    }
    if((key == NAV_UP || key == NAV_DOWN) && !c->edit) {
        m->tile = settings_cycle(m->tile, TILE_COUNT, key == NAV_UP ? -1 : 1);
        return true;
    }
    if(key != NAV_ENTER && key != NAV_RIGHT && key != NAV_LEFT) return true;
    if(m->tile == CLOCK_FORMAT) {
        if(!clock_writable(m)) {
            if(key == NAV_ENTER) clock_reload(m);
            return true;
        }
        if(key != NAV_ENTER || !c->edit) c->draft_hour_24 = key == NAV_ENTER ? c->twelve : key == NAV_RIGHT;
        c->edit = CLOCK_FORMAT;
        clock_commit(m);
    } else if(key != NAV_LEFT) {
        if(m->tile == CLOCK_ZONE) {
            if(c->job) return true;
            c->edit = CLOCK_ZONE;
            c->zone = c->known ? clock_zone_index(c->base.timezone) : clock_effective(m);
            if(c->zone == ZONE_UNKNOWN) c->zone = ZONE_SHANGHAI;
            if(c->known) c->notice = NULL;
        }
        c->detail = true;
    }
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
    if(clock_poll(m, elapsed)) m->data.info_changed = true;
    return old != m->clock.instant || m->data.info_changed;
}

const settings_controller_t clock_controller = {
    .enter = enter, .select = select_row, .input = input, .tick = tick, .item = item};
