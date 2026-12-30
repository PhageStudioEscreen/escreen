#include "pgs_app_quota.h"
#include "pgs_utils.h"
#include "source.h"
#include "alert.h"
#include "panels.h"
#include "preferences.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

enum {
    BACKGROUND = 0x09131e,
    PANEL      = 0x132432,
    TRACK      = 0x2a4051,
    WHITE      = 0xf4faff,
    MUTED      = 0xa4bbcc,
    MINT       = 0x5ce5be,
    SKY        = 0x80bcff,
    AMBER      = 0xffc26b,
    RED        = 0xff8787
};
enum { ACTIONS = 5 };
static enum { HOME, TREND, ALARMS, ACCOUNT, NETWORK, SIGN_OUT, GLANCE, WORK, QUIET } page;
static int window_id, period, sample_id;
static quota_trace_t examples[2];
static char notice[80];
static uint32_t notice_start;
static int notice_color;
static void show_notice(const char * text, int color)
{
    snprintf(notice, sizeof(notice), "%s", text);
    notice_start = lv_tick_get();
    notice_color = color;
}

static lv_obj_t *body, *status_text, *dot, *buttons[ACTIONS], *icons[ACTIONS], *captions[ACTIONS];
static lv_obj_t *countdown[2], *glance;
static lv_obj_t *plan_text, *plan_badge, *product;
static void (*leave)(uint32_t);
static int focus;
static bool demo, pending, connected, schedule_changed;
static quota_action_t operation;
static lv_obj_t * code_timer;
static uint32_t code_start;
static int action_count;
static quota_result_t live, sample, diagnosis;
static time_t updated;
static uint32_t last_poll;
enum { SYNC_MS = 300000 };
static uint32_t retry_ms = SYNC_MS;
static int failures;

static bool retryable(quota_status_t status)
{
    return status == QUOTA_CACHED || status == QUOTA_OFFLINE || status == QUOTA_USAGE_NETWORK ||
           status == QUOTA_TIMEOUT;
}

static void schedule_sync(void)
{
    static const uint32_t delays[] = {30000, 60000, 120000, SYNC_MS};
    if(!connected || !retryable(live.status)) {
        failures = 0;
        retry_ms = SYNC_MS;
        return;
    }
    retry_ms = delays[failures];
    if(failures < 3) failures++;
}

lv_obj_t * quota_box(lv_obj_t * parent, int x, int y, int w, int h, int radius, int color)
{
    lv_obj_t * obj = lv_obj_create(parent);
    lv_obj_remove_style_all(obj);
    lv_obj_remove_flag(obj, LV_OBJ_FLAG_CLICKABLE | LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_pos(obj, x, y);
    lv_obj_set_size(obj, w, h);
    lv_obj_set_style_bg_color(obj, lv_color_hex(color), 0);
    lv_obj_set_style_bg_opa(obj, LV_OPA_COVER, 0);
    lv_obj_set_style_radius(obj, radius, 0);
    return obj;
}

lv_obj_t * quota_label(lv_obj_t * parent, const char * text, const lv_font_t * font, int color, lv_align_t align, int x,
                       int y)
{
    lv_obj_t * obj = lv_label_create(parent);
    lv_obj_set_style_text_font(obj, font, 0);
    lv_obj_set_style_text_color(obj, lv_color_hex(color), 0);
    lv_label_set_text(obj, text);
    lv_obj_align(obj, align, x, y);
    return obj;
}

static bool waiting(void)
{
    return pending && operation == PAIR && live.status != QUOTA_APPROVED;
}

static bool overview(void)
{
    return demo || connected;
}

static const char * periods[] = {"本轮", "今天", "昨天", "本周", "上周", "本月", "上月"};

static void paint_actions(void)
{
    const char * names[ACTIONS]   = {"获取验证码", "登录帮助", "查看演示", ""};
    const char * symbols[ACTIONS] = {LV_SYMBOL_RIGHT, LV_SYMBOL_LIST, LV_SYMBOL_PLAY, ""};
    action_count                  = 3;
    if(page == WORK || page == QUIET) {
        action_count = 4;
        names[0]     = "取消";
        symbols[0]   = LV_SYMBOL_LEFT;
        names[1]     = "减少";
        symbols[1]   = LV_SYMBOL_MINUS;
        names[2]     = "增加";
        symbols[2]   = LV_SYMBOL_PLUS;
        names[3]     = "保存";
        symbols[3]   = LV_SYMBOL_OK;
    } else if(page == SIGN_OUT) {
        action_count = 2;
        names[0]     = "确认退出";
        symbols[0]   = LV_SYMBOL_CLOSE;
        names[1]     = "取消";
        symbols[1]   = LV_SYMBOL_LEFT;
    } else if(page == NETWORK) {
        action_count = diagnosis.status == QUOTA_LOADING ? 1 : 2;
        names[0]     = action_count == 1 ? "取消检查" : "返回";
        symbols[0]   = LV_SYMBOL_LEFT;
        names[1]     = "重新检查";
        symbols[1]   = LV_SYMBOL_REFRESH;
    } else if(page == ACCOUNT) {
        action_count = connected && !demo ? 4 : 3;
        names[0]     = "返回概览";
        symbols[0]   = LV_SYMBOL_LEFT;
        names[1]     = connected && !demo ? "查看演示" : "告警设置";
        symbols[1]   = connected && !demo ? LV_SYMBOL_PLAY : LV_SYMBOL_BELL;
        names[2]     = "检查网络";
        symbols[2]   = LV_SYMBOL_WIFI;
        names[3]     = "退出登录";
        symbols[3]   = LV_SYMBOL_CLOSE;
    } else if(page == ALARMS) {
        action_count = 5;
        names[0]     = "返回";
        symbols[0]   = LV_SYMBOL_LEFT;
        names[1]     = alert_enabled() ? "有声" : "静音";
        symbols[1]   = alert_enabled() ? LV_SYMBOL_VOLUME_MAX : LV_SYMBOL_MUTE;
        names[2]     = "试听";
        symbols[2]   = LV_SYMBOL_PLAY;
        names[3]     = "工作日";
        symbols[3]   = LV_SYMBOL_LIST;
        names[4]     = "免打扰";
        symbols[4]   = LV_SYMBOL_SETTINGS;
    } else if(page == TREND) {
        action_count              = (demo ? sample.count : live.count) > 1 ? 4 : 3;
        names[0]                  = "返回";
        symbols[0]                = LV_SYMBOL_LEFT;
        names[1]                  = "换周期";
        symbols[1]                = LV_SYMBOL_REFRESH;
        names[action_count - 2]   = periods[(period + PERIODS) % (PERIODS + 1)];
        symbols[action_count - 2] = LV_SYMBOL_LEFT;
        names[action_count - 1]   = periods[(period + 1) % (PERIODS + 1)];
        symbols[action_count - 1] = LV_SYMBOL_RIGHT;
    } else if(pending && !demo && operation != QUERY) {
        action_count = 1;
        names[0]     = waiting() ? "取消登录" : "请稍候";
        symbols[0]   = waiting() ? LV_SYMBOL_CLOSE : LV_SYMBOL_REFRESH;
    } else if(overview()) {
        action_count = 5;
        names[0]     = demo ? "换样例" : pending ? "同步中" : retryable(live.status) ? "重试" : "刷新";
        symbols[0]   = LV_SYMBOL_REFRESH;
        names[1]     = "趋势";
        symbols[1]   = LV_SYMBOL_BARS;
        names[2]     = "极简";
        symbols[2]   = LV_SYMBOL_EYE_OPEN;
        names[3]     = "告警";
        symbols[3]   = alert_enabled() && !prefs_quiet(prefs_get(), time(NULL)) ? LV_SYMBOL_BELL : LV_SYMBOL_MUTE;
        names[4]     = demo ? "退出" : "账号";
        symbols[4]   = demo ? LV_SYMBOL_LEFT : LV_SYMBOL_LIST;
    }
    if(focus >= action_count) focus = 0;
    int width = (519 / action_count) - 9;
    for(int i = 0; i < ACTIONS; i++) {
        if(i >= action_count) {
            lv_obj_add_flag(buttons[i], LV_OBJ_FLAG_HIDDEN);
            continue;
        }
        lv_obj_remove_flag(buttons[i], LV_OBJ_FLAG_HIDDEN);
        lv_obj_set_pos(buttons[i], 13 + i * (width + 9), 188);
        lv_obj_set_width(buttons[i], width);
        bool selected = (page == WORK || page == QUIET) ? i == 3 : focus == i;
        int accent    = ((page == ACCOUNT && i == 3) || (page == SIGN_OUT && i == 0)) ? RED : MINT;
        lv_obj_set_style_bg_color(buttons[i], lv_color_hex(selected ? accent : PANEL), 0);
        lv_color_t color = lv_color_hex(selected ? BACKGROUND : WHITE);
        lv_obj_set_style_text_color(icons[i], color, 0);
        lv_obj_set_style_text_color(captions[i], color, 0);
        lv_label_set_text(icons[i], symbols[i]);
        lv_label_set_text(captions[i], names[i]);
        lv_obj_update_layout(captions[i]);
        lv_obj_align(icons[i], LV_ALIGN_CENTER, -(lv_obj_get_width(captions[i]) + 8) / 2, 0);
    }
}

static void duration(char * buf, size_t n, int minutes, int index)
{
    if(!minutes)
        snprintf(buf, n, "周期 %d", index + 1);
    else if(minutes % 1440 == 0)
        snprintf(buf, n, "%d 天", minutes / 1440);
    else if(minutes % 60 == 0)
        snprintf(buf, n, "%d 小时", minutes / 60);
    else
        snprintf(buf, n, "%d 分钟", minutes);
}

static void meter(lv_obj_t * card, int left, bool small, int color, int level, bool cached)
{
    int size       = small ? 102 : 122;
    int cx         = small ? 60 : 88;
    lv_obj_t * arc = lv_arc_create(card);
    lv_obj_remove_style_all(arc);
    lv_obj_remove_flag(arc, LV_OBJ_FLAG_CLICKABLE | LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_size(arc, size, size);
    lv_obj_align(arc, LV_ALIGN_LEFT_MID, cx - size / 2, 3);
    lv_arc_set_rotation(arc, 127);
    lv_arc_set_bg_angles(arc, 0, 286);
    for(int i = 0; i < 2; i++) {
        lv_part_t part = i ? LV_PART_INDICATOR : LV_PART_MAIN;
        lv_obj_set_style_arc_width(arc, small ? 8 : 10, part);
        lv_obj_set_style_arc_rounded(arc, true, part);
        lv_obj_set_style_arc_color(arc, lv_color_hex(i ? color : TRACK), part);
    }
    lv_arc_set_value(arc, left < 0 ? 0 : left);
    char text[16] = "--";
    if(left >= 0) snprintf(text, sizeof(text), "%d%%", left);
    quota_label(arc, text, small ? &lv_font_montserrat_26 : &lv_font_montserrat_32, color, LV_ALIGN_CENTER, 0, -5);
    quota_label(arc,
                left < 0     ? "待更新"
                : cached     ? "上次剩余"
                : left == 0  ? "已用尽"
                : level >= 3 ? "紧急"
                : level == 2 ? "偏低"
                : level == 1 ? "过快"
                             : "剩余",
                cached && small ? base_font_14 : base_font_16, WHITE, LV_ALIGN_CENTER, 0, cached && small ? 19 : 23);
}

static void show_window(const quota_window_t * w, int i, bool small, time_t now)
{
    bool cached     = !demo && live.status == QUOTA_CACHED;
    bool expired    = (w->reset && w->reset <= now) || (cached && !source_trace(i)->count);
    int color       = (expired || cached) ? MUTED : w->level >= 3 ? RED : w->level > 0 ? AMBER : i ? SKY : MINT;
    lv_obj_t * card = quota_box(body, i * 260, 0, small ? 250 : 510, 134, 18, PANEL);
    meter(card, expired ? -1 : w->left, small, color, w->level, cached);
    char period_name[32], text[96];
    bool budget = !expired && w->minutes == 10080 && w->budget >= 0;
    duration(period_name, sizeof(period_name), w->minutes, i);
    int x = small ? 119 : 197;
    if(!small) {
        quota_box(card, 172, 22, 1, 90, 0, TRACK);
        if(!expired && !cached) {
            snprintf(text, sizeof(text), "已用 %d%%", 100 - w->left);
            quota_label(card, text, base_font_16, MUTED, LV_ALIGN_TOP_RIGHT, -22, 16);
        }
    }
    snprintf(text, sizeof(text), "%s 额度", period_name);
    quota_label(card, text, small ? base_font_16 : base_font_20, WHITE, LV_ALIGN_TOP_LEFT, x,
                budget  ? 8
                : small ? 20
                        : 13);
    countdown[i] =
        quota_label(card, "", small ? base_font_18 : base_font_24, color, LV_ALIGN_LEFT_MID, x, budget ? 11 : 0);
    if(budget) {
        int gap = w->reserve - w->left;
        char amount[16], total[16];
        points_text(amount, sizeof(amount), LV_MAX(0, w->budget - w->spent));
        points_text(total, sizeof(total), w->budget);
        if(small)
            snprintf(text, sizeof(text), "今日余 %s 点", amount);
        else if(gap >= 5)
            snprintf(text, sizeof(text), "今日余 %s 点  ·  累计超 %d 点", amount, gap);
        else
            snprintf(text, sizeof(text), "今日余 %s 点  ·  预算 %s 点", amount, total);
        quota_label(card, text, small ? base_font_14 : base_font_16, gap >= 5 ? color : MUTED, LV_ALIGN_TOP_LEFT, x,
                    small ? 36 : 35);
    }
    struct tm local;
    if(cached && expired)
        strcpy(text, small ? "只保留历史" : "本轮已结束，历史统计仍可查看");
    else if(w->reset && localtime_r(&w->reset, &local)) {
        strftime(text, sizeof(text), small ? "%m/%d %H:%M 重置" : "重置时间    %m 月 %d 日  %H:%M", &local);
    } else
        strcpy(text, "重置时间未知");
    quota_label(card, text, small ? base_font_14 : base_font_16, MUTED, LV_ALIGN_BOTTOM_LEFT, x,
                budget  ? -8
                : small ? -19
                        : -14);
}

static void tick_windows(time_t now)
{
    const quota_result_t * result = demo ? &sample : &live;
    for(int i = 0; i < result->count; i++) {
        if(!countdown[i]) continue;
        time_t reset      = result->windows[i].reset;
        long long seconds = (long long)reset - now;
        char text[64];
        if(result->status == QUOTA_CACHED) {
            uint32_t elapsed = lv_tick_elaps(last_poll);
            unsigned retry   = elapsed >= retry_ms ? 0 : (retry_ms - elapsed + 999) / 1000;
            if(pending)
                strcpy(text, "正在重试");
            else
                snprintf(text, sizeof(text), "%u 秒后重试", retry);
        } else if(!reset)
            strcpy(text, "暂无倒计时");
        else if(seconds <= 0)
            strcpy(text, "等待更新");
        else if(seconds >= 100 * 86400)
            snprintf(text, sizeof(text), "%lld 天", seconds / 86400);
        else if(seconds >= 86400)
            snprintf(text, sizeof(text),
                     result->count == 2 ? "%lld天 %02lld时 %02lld分" : "%lld 天 %02lld 时 %02lld 分", seconds / 86400,
                     seconds / 3600 % 24, seconds / 60 % 60);
        else
            snprintf(text, sizeof(text), "%02lld:%02lld:%02lld", seconds / 3600, seconds / 60 % 60, seconds % 60);
        if(result->status == QUOTA_OK && result->count == 1 && seconds > 0) strcat(text, " 后重置");
        if(strcmp(lv_label_get_text(countdown[i]), text)) lv_label_set_text(countdown[i], text);
    }
}

static void message(const char * title, const char * detail, int color)
{
    lv_obj_t * panel = quota_box(body, 0, 0, 510, 134, 18, PANEL);
    quota_label(panel, title, base_font_24, color, LV_ALIGN_CENTER, 0, -21);
    quota_label(panel, detail, base_font_16, WHITE, LV_ALIGN_CENTER, 0, 20);
}

static void draw_trend(lv_event_t * event)
{
    const quota_trace_t * t = lv_event_get_user_data(event);
    lv_layer_t * layer      = lv_event_get_layer(event);
    lv_area_t a;
    lv_obj_get_coords(lv_event_get_current_target(event), &a);
    lv_draw_line_dsc_t line;
    lv_draw_line_dsc_init(&line);
    line.width       = 3;
    line.round_start = line.round_end = true;
    line.color                        = lv_color_hex(window_id ? SKY : MINT);
    int64_t span                      = t->stamp[t->count - 1] - t->stamp[0];
    if(span <= 0) return;
    for(int i = 0; i < t->count; i++) {
        line.p2.x = a.x1 + 3 + (int)(434LL * (t->stamp[i] - t->stamp[0]) / span);
        line.p2.y = a.y1 + 3 + (100 - t->left[i]) * 57 / 100;
        if(i && t->stamp[i] - t->stamp[i - 1] <= 2 * t->step + 60)
            lv_draw_line(layer, &line);
        else {
            line.p1 = line.p2;
            line.p1.x--;
            lv_draw_line(layer, &line);
        }
        line.p1 = line.p2;
    }
    lv_draw_rect_dsc_t mark;
    lv_draw_rect_dsc_init(&mark);
    mark.bg_color  = lv_color_hex(WHITE);
    mark.radius    = 4;
    lv_area_t rect = {line.p2.x - 3, line.p2.y - 3, line.p2.x + 3, line.p2.y + 3};
    lv_draw_rect(layer, &mark, &rect);
}

static void graph_time(lv_obj_t * panel, time_t stamp, bool week, bool end)
{
    struct tm tm;
    char text[24];
    if(!localtime_r(&stamp, &tm)) return;
    strftime(text, sizeof(text), week ? "%m/%d %H:%M" : "%H:%M", &tm);
    quota_label(panel, text, base_font_14, MUTED, end ? LV_ALIGN_BOTTOM_RIGHT : LV_ALIGN_BOTTOM_LEFT, end ? -18 : 52,
                -6);
}

static int selected_bin = -1;
static int bin_count, bin_left, bin_width;
static void render(void);

static void select_bin(lv_event_t * event)
{
    (void)event;
    lv_point_t point;
    lv_indev_get_point(lv_indev_active(), &point);
    int x = point.x - 13 - bin_left;
    if(x < 0 || x >= bin_width * bin_count) return;
    int index    = x / bin_width;
    selected_bin = selected_bin == index ? -1 : index;
    render();
}

static void describe_bin(char * text, size_t n, int index, int value)
{
    char when[24];
    if(period <= 2)
        snprintf(when, sizeof(when), "%02d:00", index);
    else if(period <= 4) {
        const char * names[] = {"周一", "周二", "周三", "周四", "周五", "周六", "周日"};
        snprintf(when, sizeof(when), "%s", names[index % 7]);
    } else
        snprintf(when, sizeof(when), "%d 日", index + 1);
    if(value >= 0)
        snprintf(text, n, "%s  ·  消耗 %d 个百分点", when, value);
    else
        snprintf(text, n, "%s  ·  暂无采样", when);
}

static void show_trend(const quota_result_t * result)
{
    bin_count = 0;
    if((result->status != QUOTA_OK && result->status != QUOTA_CACHED) || !result->count) {
        message("暂无实时数据", "同步成功后可查看本轮趋势与日历统计", MUTED);
        return;
    }
    if(window_id >= result->count) window_id = 0;
    const quota_window_t * w = &result->windows[window_id];
    const quota_trace_t * t  = demo ? &examples[window_id] : source_trace(window_id);
    lv_obj_t * panel         = quota_box(body, 0, 0, 510, 134, 18, PANEL);
    char name[32], text[96];
    duration(name, sizeof(name), w->minutes, window_id);
    snprintf(text, sizeof(text), "%s  ·  %s", periods[period], name);
    quota_label(panel, text, base_font_18, WHITE, LV_ALIGN_TOP_LEFT, 16, 8);
    int accent = window_id ? SKY : MINT;
    if(result->history_error || (!period && w->reset && w->reset <= time(NULL))) {
        quota_label(panel, result->history_error ? "记录不可用，请检查本机存储" : "等待新周期数据", base_font_16, AMBER,
                    LV_ALIGN_CENTER, 0, 10);
        return;
    }
    if(!period) {
        if(result->status == QUOTA_CACHED && !t->count) {
            quota_label(panel, "本轮暂无数据，可切换到日历统计", base_font_16, MUTED, LV_ALIGN_CENTER, 0, 10);
            return;
        }
        if(result->status == QUOTA_CACHED)
            snprintf(text, sizeof(text), "上次剩余 %d%%", w->left);
        else if(w->eta > 0 && w->reset > 0 && (int64_t)w->eta * 60 < w->reset - (demo ? time(NULL) : updated))
            snprintf(text, sizeof(text), "剩余 %d%%  ·  预计还能用 %d时%02d分", w->left, w->eta / 60, w->eta % 60);
        else
            snprintf(text, sizeof(text), "剩余 %d%%", w->left);
        quota_label(panel, text, base_font_16, accent, LV_ALIGN_TOP_RIGHT, -16, 10);
        if(result->status == QUOTA_OK) {
            usage_speed(text, sizeof(text), w);
            quota_label(panel, text, base_font_14, MUTED, LV_ALIGN_BOTTOM_MID, 0, -6);
        }
        if(t->count < 2) {
            quota_label(panel, "正在积累样本，下次同步后再看", base_font_16, MUTED, LV_ALIGN_CENTER, 0, 11);
            return;
        }
        for(int i = 0; i < 3; i++) {
            snprintf(text, sizeof(text), "%d%%", 100 - 50 * i);
            quota_label(panel, text, base_font_14, MUTED, LV_ALIGN_TOP_RIGHT, -465, 36 + i * 28);
            quota_box(panel, 54, 45 + i * 28, 437, 1, 0, TRACK);
        }
        lv_obj_t * graph = quota_box(panel, 52, 42, 441, 64, 0, PANEL);
        lv_obj_set_style_bg_opa(graph, LV_OPA_TRANSP, 0);
        lv_obj_add_event_cb(graph, draw_trend, LV_EVENT_DRAW_MAIN, (void *)t);
        graph_time(panel, t->stamp[0], w->minutes >= 1440, false);
        graph_time(panel, t->stamp[t->count - 1], w->minutes >= 1440, true);
        return;
    }
    int n = t->length[period - 1], total = 0, peak = -1;
    const int * values = t->bins[period - 1];
    for(int i = 0; i < n; i++) {
        if(values[i] >= 0) total += values[i];
        if(values[i] > peak) peak = values[i];
    }
    if(peak < 0) {
        quota_label(panel, "此时段没有连续采样记录", base_font_16, MUTED, LV_ALIGN_CENTER, 0, 10);
        return;
    }
    bin_count = n;
    bin_width = 470 / n;
    bin_left  = 30 + (470 - bin_width * n) / 2;
    if(selected_bin >= n) selected_bin = -1;
    if(selected_bin >= 0)
        describe_bin(text, sizeof(text), selected_bin, values[selected_bin]);
    else
        snprintf(text, sizeof(text), "观测消耗  %d 个百分点", total);
    quota_label(panel, text, base_font_16, accent, LV_ALIGN_TOP_RIGHT, -16, 10);
    lv_obj_add_flag(panel, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_add_event_cb(panel, select_bin, LV_EVENT_CLICKED, NULL);
    snprintf(text, sizeof(text), "%d", peak);
    quota_label(panel, text, &lv_font_montserrat_12, MUTED, LV_ALIGN_TOP_RIGHT, -480, 32);
    quota_box(panel, bin_left, 40, bin_width * n, 1, 0, TRACK);
    for(int i = 0; i < n; i++) {
        int x       = bin_left + i * bin_width;
        int v       = values[i];
        bool picked = i == selected_bin;
        if(picked) quota_box(panel, x, 37, bin_width, 63, 5, 0x324c60);
        if(v < 0)
            quota_box(panel, x + bin_width / 2 - 2, 92, 4, 4, 2, picked ? WHITE : TRACK);
        else {
            int height = peak ? 3 + v * 53 / peak : 3;
            int bw     = bin_width > 36 ? 34 : bin_width - 5;
            quota_box(panel, x + (bin_width - bw) / 2, 96 - height, bw, height, 4, picked ? WHITE : accent);
        }
    }
    if(n == 7) {
        const char * days[] = {"一", "二", "三", "四", "五", "六", "日"};
        for(int i = 0; i < 7; i++)
            quota_label(panel, days[i], base_font_14, i == selected_bin ? WHITE : MUTED, LV_ALIGN_TOP_LEFT,
                        bin_left + i * bin_width + bin_width / 2 - 7, 103);
    } else {
        quota_label(panel, n == 24 ? "0 时" : "1 日", base_font_14, MUTED, LV_ALIGN_BOTTOM_LEFT, bin_left, -8);
        if(n == 24)
            strcpy(text, "23 时");
        else
            snprintf(text, sizeof(text), "%d 日", n);
        quota_label(panel, text, base_font_14, MUTED, LV_ALIGN_BOTTOM_RIGHT, -18, -8);
        quota_label(panel, "点按看明细  ·  灰点为缺测", base_font_14, MUTED, LV_ALIGN_BOTTOM_MID, 0, -8);
    }
}

static void show_alarms(void)
{
    lv_obj_t * panel = quota_box(body, 0, 0, 510, 134, 18, PANEL);
    quota_label(panel, "额度告警", base_font_20, WHITE, LV_ALIGN_TOP_LEFT, 17, 8);
    quota_label(panel,
                !alert_enabled()                       ? "静音 · 仅视觉提醒"
                : prefs_quiet(prefs_get(), time(NULL)) ? "免打扰中"
                                                       : "提示音已开启",
                base_font_16, MINT, LV_ALIGN_TOP_RIGHT, -18, 10);
    quota_label(panel, "5 小时", base_font_16, MINT, LV_ALIGN_TOP_LEFT, 18, 41);
    quota_label(panel, "剩余 20% / 10%   ·   最后 15 分钟静默", base_font_16, WHITE, LV_ALIGN_TOP_LEFT, 104, 41);
    quota_label(panel, "7 天", base_font_16, SKY, LV_ALIGN_TOP_LEFT, 18, 69);
    quota_label(panel, "按工作日分配，超预算 5 / 15 个百分点", base_font_16, WHITE, LV_ALIGN_TOP_LEFT, 104, 69);
    quota_label(panel, "预算按剩余工作时长分配。恢复提醒可在免打扰中设置。", base_font_14, MUTED, LV_ALIGN_TOP_LEFT, 18,
                102);
}

static void login_card(void)
{
    static const char url[] = "https://auth.openai.com/codex/device";
    lv_obj_t * panel        = quota_box(body, 0, 0, 510, 134, 16, PANEL);
    lv_obj_t * paper        = quota_box(panel, 0, 0, 134, 134, 14, 0xffffff);
    lv_obj_t * qr           = lv_qrcode_create(paper);
    lv_qrcode_set_size(qr, 100);
    lv_obj_center(qr);
    if(lv_qrcode_update(qr, url, strlen(url)) != LV_RESULT_OK) lv_obj_add_flag(qr, LV_OBJ_FLAG_HIDDEN);
    quota_label(panel, "手机扫码，或复制网址到浏览器", base_font_20, WHITE, LV_ALIGN_TOP_LEFT, 151, 8);
    quota_label(panel, url, base_font_16, MINT, LV_ALIGN_TOP_LEFT, 151, 38);
    if(live.status == QUOTA_CODE) {
        quota_label(panel, live.code, strlen(live.code) > 12 ? &lv_font_montserrat_22 : &lv_font_montserrat_28, MINT,
                    LV_ALIGN_TOP_LEFT, 151, 63);
        code_timer = quota_label(panel, "", base_font_14, MUTED, LV_ALIGN_BOTTOM_LEFT, 151, -9);
    } else {
        quota_label(panel, "手机需能访问 OpenAI，必要时请科学上网", base_font_16, AMBER, LV_ALIGN_TOP_LEFT, 151, 68);
        quota_label(panel, pending ? "正在获取验证码…" : "点「获取验证码」，在网页输入并确认", base_font_16, WHITE,
                    LV_ALIGN_TOP_LEFT, 151, 98);
    }
}

static void show_status(quota_status_t status)
{
    switch(status) {
        case QUOTA_LOGIN:
        case QUOTA_CODE: login_card(); break;
        case QUOTA_LOADING:
            if(operation == PAIR)
                login_card();
            else if(operation == LOGOUT)
                message("正在退出登录", "清除本机会话并尝试撤销授权", MINT);
            else
                message("正在读取额度", "直接连接 ChatGPT，请稍候", MINT);
            break;
        case QUOTA_APPROVED: message("手机已确认", "正在完成登录并查询额度", MINT); break;
        case QUOTA_MISSING: message("同步组件不可用", "请检查系统 Python 3 与应用资源", AMBER); break;
        case QUOTA_TIMEOUT: message("连接超时", "请检查网络后重试", AMBER); break;
        case QUOTA_OFFLINE: message("暂时无法连接", "请检查网络能否访问 OpenAI 服务", AMBER); break;
        case QUOTA_EMPTY: message("没有可用的额度窗口", "当前账号未返回 Codex 限额，请稍后刷新", AMBER); break;
        case QUOTA_INVALID: message("无法识别服务数据", "请稍后重试或更新应用", AMBER); break;
        case QUOTA_STORAGE: message("登录存储不可用", "请检查本机存储，或从账号管理清除旧会话", AMBER); break;
        case QUOTA_EXPIRED: message("验证码已过期", "请重新获取验证码，旧码不再使用", AMBER); break;
        case QUOTA_DENIED: message("暂时无法授权", "请检查设备代码登录开关、账号权限和网络", AMBER); break;
        case QUOTA_BUSY: message("请求过于频繁", "请稍后再试", AMBER); break;
        case QUOTA_CLOCK: message("证书不在有效期内", "请核对设备日期和时间，若正确请检查证书", AMBER); break;
        case QUOTA_CLOCK_SKEW: message("设备时间早于历史记录", "请校准系统时间后重试，原有记录已保留", AMBER); break;
        case QUOTA_CA: message("证书链不受信任", "请检查系统根证书和网络代理", AMBER); break;
        case QUOTA_HOSTNAME: message("证书与域名不符", "请检查网络登录页或代理，勿输入验证码", AMBER); break;
        case QUOTA_USAGE_NETWORK: message("额度服务不可达", "请检查屏幕网络能否访问 chatgpt.com", AMBER); break;
        case QUOTA_TLS: message("安全连接失败", "请检查网络代理或 TLS 连接", AMBER); break;
        case QUOTA_LOCAL: message("已清除本机登录", "未确认远端撤销，请在 ChatGPT 检查账号安全", AMBER); break;
        default: break;
    }
}

static void update_code_timer(void)
{
    if(!code_timer) return;
    int left = live.seconds - (int)(lv_tick_elaps(code_start) / 1000);
    if(left < 0) left = 0;
    char text[96];
    snprintf(text, sizeof(text), "在官方网页输入此码，切勿分享     %02d:%02d", left / 60, left % 60);
    if(strcmp(text, lv_label_get_text(code_timer))) lv_label_set_text(code_timer, text);
}

static void show_network(void)
{
    lv_obj_t * panel      = quota_box(body, 0, 0, 510, 134, 18, PANEL);
    const char * titles[] = {"登录服务", "额度服务"};
    const char * hosts[]  = {"auth.openai.com", "chatgpt.com"};
    for(int i = 0; i < 2; i++) {
        int status = diagnosis.network[i];
        int y      = 14 + i * 42;
        quota_label(panel, titles[i], base_font_18, WHITE, LV_ALIGN_TOP_LEFT, 16, y);
        quota_label(panel, hosts[i], base_font_16, MUTED, LV_ALIGN_TOP_LEFT, 110, y + 1);
        char detail[48];
        int color = AMBER;
        if(diagnosis.status == QUOTA_LOADING)
            strcpy(detail, "检查中…");
        else if(diagnosis.status == QUOTA_TIMEOUT)
            strcpy(detail, "检查超时");
        else if(diagnosis.status != QUOTA_OK)
            strcpy(detail, "无法检查");
        else if((i == 0 && (status == 200 || status == 302 || status == 303)) || (i == 1 && status == 401)) {
            color = MINT;
            strcpy(detail, "连接正常");
        } else if(status == -1)
            strcpy(detail, "安全连接失败");
        else if(status == -2)
            strcpy(detail, "连接超时");
        else if(status == -3)
            strcpy(detail, "域名解析失败");
        else if(status == 0)
            strcpy(detail, "无法连接");
        else
            snprintf(detail, sizeof(detail), "HTTP %d", status);
        quota_label(panel, detail, base_font_16, color, LV_ALIGN_TOP_RIGHT, -16, y + 1);
    }
    quota_box(panel, 16, 91, 478, 1, 0, TRACK);
    quota_label(panel, "仅检查服务连接，不发送账号信息，也不代表已登录。", base_font_14, MUTED, LV_ALIGN_TOP_LEFT, 16,
                101);
}

static void check_network(void)
{
    page      = NETWORK;
    focus     = 0;
    notice[0] = 0;
    diagnosis = (quota_result_t){.status = source_start(CHECK_NETWORK)};
    render();
}

static void render(void)
{
    lv_obj_clean(body);
    countdown[0] = countdown[1] = code_timer = NULL;
    const quota_result_t * result            = demo ? &sample : &live;
    time_t now                               = time(NULL);
    if(page == GLANCE) {
        lv_obj_remove_flag(glance, LV_OBJ_FLAG_HIDDEN);
        glance_draw(glance, result, demo, notice, notice_color);
        return;
    }
    lv_obj_add_flag(glance, LV_OBJ_FLAG_HIDDEN);
    char text[96];
    struct tm local;
    int color = MINT;
    if(page == WORK || page == QUIET) {
        strcpy(text, "左右选择 · 上下调整 · 确认保存");
        color = MUTED;
    } else if(page == NETWORK) {
        strcpy(text, "网络检查");
        color = SKY;
    } else if(demo) {
        strcpy(text, "演示数据");
        color = AMBER;
    } else if(waiting())
        strcpy(text, live.status == QUOTA_CODE ? "等待手机确认" : "正在连接");
    else if(live.status == QUOTA_CACHED) {
        color = AMBER;
        if(localtime_r(&live.cached_at, &local))
            strftime(text, sizeof(text), "离线 · %m/%d %H:%M", &local);
        else
            strcpy(text, "离线记录");
    } else if(pending)
        strcpy(text, operation == LOGOUT ? "退出中" : "同步中");
    else if(!connected) {
        strcpy(text, "未登录");
        color = MUTED;
    } else if(retryable(live.status)) {
        snprintf(text, sizeof(text), "离线 · 重试间隔 %u 秒", retry_ms / 1000);
        color = AMBER;
    } else if(live.status != QUOTA_OK) {
        strcpy(text, "未同步");
        color = AMBER;
    } else if(localtime_r(&updated, &local))
        strftime(text, sizeof(text), "%H:%M:%S 更新", &local);
    else
        strcpy(text, "已同步");
    if(result->plan[0] && page != WORK && page != QUIET) {
        lv_obj_remove_flag(plan_badge, LV_OBJ_FLAG_HIDDEN);
        lv_label_set_text(plan_text, result->plan);
        bool pro = !strncmp(result->plan, "Pro", 3);
        lv_obj_set_style_bg_color(plan_badge, lv_color_hex(pro ? 0x483667 : 0x243f61), 0);
        lv_obj_set_style_text_color(plan_text, lv_color_hex(pro ? 0xe4c4ff : 0xa5d4ff), 0);
        lv_obj_update_layout(plan_text);
        int width = lv_obj_get_width(plan_text) + 15;
        lv_obj_set_width(plan_badge, width);
        lv_obj_set_x(product, 164 + width);
    } else {
        lv_obj_add_flag(plan_badge, LV_OBJ_FLAG_HIDDEN);
        lv_obj_set_x(product, 162);
    }
    if(notice[0] && (!demo || page == ALARMS || page == WORK || page == QUIET)) {
        snprintf(text, sizeof(text), "%s", notice);
        color = notice_color;
    } else if(!demo && live.history_error) {
        strcpy(text, "记录未保存");
        color = AMBER;
    }
    lv_label_set_text(status_text, text);
    lv_obj_set_style_bg_color(dot, lv_color_hex(color), 0);
    lv_obj_align_to(dot, status_text, LV_ALIGN_OUT_LEFT_MID, -8, 0);
    if(page == WORK || page == QUIET)
        editor_draw(body);
    else if(page == SIGN_OUT)
        message("确认退出登录？", "本机登录和用量记录将被清除，重新登录需要扫码。", AMBER);
    else if(page == NETWORK)
        show_network();
    else if(page == TREND)
        show_trend(result);
    else if(page == ALARMS)
        show_alarms();
    else if(page == ACCOUNT) {
        lv_obj_t * panel = quota_box(body, 0, 0, 510, 134, 18, PANEL);
        if(connected && !demo) {
            strcpy(text, live.plan[0] ? "账号管理" : "账号管理 · 未返回套餐信息");
            quota_label(panel, text, base_font_20, MINT, LV_ALIGN_TOP_LEFT, 20, 12);
            quota_label(panel, "每 5 分钟同步，统计仅保留本月及上月。", base_font_16, WHITE, LV_ALIGN_TOP_LEFT, 20, 45);
            quota_label(panel, "退出将清除登录和用量记录，并尝试撤销授权。", base_font_16, WHITE, LV_ALIGN_TOP_LEFT, 20,
                        72);
            quota_label(panel, "小时明细只保留今天和昨天。再次登录需重新扫码。", base_font_14, MUTED, LV_ALIGN_TOP_LEFT,
                        20, 102);
        } else {
            quota_label(panel, "在 ChatGPT 设置 > 安全 中开启设备代码登录。", base_font_16, WHITE, LV_ALIGN_TOP_LEFT,
                        18, 10);
            quota_label(panel, "手机无法访问？换用能访问 OpenAI 的设备。", base_font_16, WHITE, LV_ALIGN_TOP_LEFT, 18,
                        39);
            quota_label(panel, "在浏览器粘贴或手输首页网址，仅在官方页面输入验证码。", base_font_16, WHITE,
                        LV_ALIGN_TOP_LEFT, 18, 68);
            quota_label(panel, "Codex 授权并非只读，登录保存在本机。仅在可信设备使用。", base_font_14, AMBER,
                        LV_ALIGN_TOP_LEFT, 18, 100);
        }
    } else if(result->status == QUOTA_OK || result->status == QUOTA_CACHED) {
        for(int i = 0; i < result->count; i++) show_window(&result->windows[i], i, result->count == 2, now);
        tick_windows(now);
    } else
        show_status(result->status);
    update_code_timer();
    paint_actions();
}

static void start(quota_action_t action)
{
    if(pending) return;
    operation = action;
    if(action == QUERY) schedule_changed = false;
    quota_status_t state = source_start(action);
    pending              = state == QUOTA_LOADING;
    if(!pending || action != QUERY || live.count == 0) live = (quota_result_t){.status = state};
    connected = source_has_session();
    last_poll = lv_tick_get();
    render();
}

static void poll_source(lv_timer_t * timer)
{
    (void)timer;
    time_t now = time(NULL);
    static bool was_quiet;
    bool quiet = prefs_quiet(prefs_get(), now);
    if(quiet != was_quiet) {
        was_quiet = quiet;
        if(page == GLANCE || page == HOME || page == ALARMS) render();
    }
    if(alert_failed()) {
        show_notice("音频不可用", AMBER);
        render();
    } else if(notice[0] && lv_tick_elaps(notice_start) > 10000) {
        notice[0] = 0;
        render();
    }
    if(page == NETWORK && diagnosis.status == QUOTA_LOADING) {
        if(source_poll(&diagnosis)) render();
        return;
    }
    if(live.status == QUOTA_CODE && lv_tick_elaps(code_start) >= (uint32_t)live.seconds * 1000U) {
        source_cancel();
        live    = (quota_result_t){.status = QUOTA_EXPIRED};
        pending = false;
        render();
    } else if(source_poll(&live)) {
        if(live.status == QUOTA_CODE)
            code_start = lv_tick_get();
        else if(live.status != QUOTA_APPROVED) {
            pending   = false;
            connected = source_has_session();
            schedule_sync();
            updated   = now;
            last_poll = lv_tick_get();
            if(operation != QUERY) focus = 0;
            if(!connected && !demo) page = HOME;
            if(!demo) notice[0] = 0;
            if(live.status == QUOTA_OK && live.alert > 0 && !demo) {
                const quota_window_t * w = &live.windows[live.alert - 1];
                if(w->reset && w->reset <= now) {
                    render();
                    return;
                }
                char title[32], msg[80];
                duration(title, sizeof(title), w->minutes, live.alert - 1);
                if(w->left && w->reserve - w->left >= 5)
                    snprintf(msg, sizeof(msg), "周预算超 %d 点", w->reserve - w->left);
                else
                    snprintf(msg, sizeof(msg), "%s %s %d%%", title, w->level == 1 ? "过快" : "剩余", w->left);
                show_notice(msg, w->level >= 3 ? RED : AMBER);
                alert_play(w->level);
            } else if(live.status == QUOTA_OK && live.recovered > 0 && !demo && prefs_get()->recovery) {
                const quota_window_t * w = &live.windows[live.recovered - 1];
                char name[32], msg[80];
                duration(name, sizeof(name), w->minutes, live.recovered - 1);
                snprintf(msg, sizeof(msg), "%s额度已恢复", name);
                show_notice(msg, MINT);
                alert_play(ALERT_RECOVERY);
            }
        }
        render();
    }
    update_code_timer();
    if(demo) {
        for(int i = 0; i < sample.count; i++) {
            if(sample.windows[i].reset <= now && sample.windows[i].left >= 0) {
                sample.windows[i].left = -1;
                render();
            }
        }
    } else if(connected && !pending) {
        bool due = schedule_changed || lv_tick_elaps(last_poll) >= retry_ms;
        for(int i = 0; i < live.count; i++) {
            time_t reset = live.windows[i].reset;
            if(reset > updated && now >= reset) due = true;
        }
        if(due) {
            start(QUERY);
            return;
        }
    }
    if(page == GLANCE)
        glance_tick(now);
    else
        tick_windows(now);
}

static void back(void)
{
    if(page == WORK || page == QUIET)
        page = ALARMS;
    else if(page == NETWORK || page == SIGN_OUT) {
        if(page == NETWORK && diagnosis.status == QUOTA_LOADING) source_cancel();
        page = ACCOUNT;
    } else if(waiting()) {
        source_cancel();
        pending = false;
        live    = (quota_result_t){.status = QUOTA_LOGIN};
    } else if(page != HOME)
        page = HOME;
    else if(demo)
        demo = false;
    else {
        leave(LV_KEY_ESC);
        return;
    }
    notice[0] = 0;
    focus     = 0;
    render();
}

static void make_sample(int index)
{
    bool pro   = index == 1 || index == 3;
    time_t now = time(NULL);
    memset(&sample, 0, sizeof(sample));
    strcpy(sample.plan, pro ? "Pro" : "Plus");
    sample.count      = pro ? 1 : 2;
    sample.windows[0] = pro          ? (quota_window_t){65, 10080, now + 561600, 3, 1480, 80}
                        : index == 0 ? (quota_window_t){57, 300, now + 8123, 0, 0, 0}
                                     : (quota_window_t){0, 300, now + 800, 4, 0, 0};
    if(index == 1) sample.windows[0] = (quota_window_t){53, 10080, now + 460800, 2, 2280, 60};
    sample.windows[1] = index == 0 ? (quota_window_t){72, 10080, now + 314100, 0, 0, 60}
                                   : (quota_window_t){12, 10080, now + 240000, 3, 0, 40};
    for(int i = 0; i < sample.count; i++) {
        quota_window_t * w = &sample.windows[i];
        w->speed[0]        = w->minutes == 300 ? 12 : 3;
        w->speed[1]        = w->minutes == 300 ? 21 : 7;
        w->budget          = w->minutes == 300 ? -1 : index == 1 ? 1625 : pro ? 2000 : 1875;
        w->spent           = index == 1 ? 1200 : pro ? 3500 : index == 0 ? 600 : 2600;
        quota_trace_t * t  = &examples[i];
        t->count           = index == 3 ? 7 : 24;
        t->step            = w->minutes == 300 ? 300 : 7200;
        for(int j = 0; j < t->count; j++) {
            t->stamp[j] = now - (t->count - 1 - j) * t->step;
            t->left[j]  = 100 - (100 - w->left) * (j + j / 3 * 2 + j / 7 * 3) / (index == 3 ? 10 : 46);
        }
        t->left[t->count - 1] = w->left;
        struct tm local;
        localtime_r(&now, &local);
        int hour = local.tm_hour, weekday = (local.tm_wday + 6) % 7, day = local.tm_mday;
        local.tm_mday = 0;
        mktime(&local);
        int previous = local.tm_mday;
        local.tm_mon += 2;
        local.tm_mday = 0;
        mktime(&local);
        int lengths[] = {24, 24, 7, 7, local.tm_mday, previous};
        int active[]  = {hour + 1, 24, weekday + 1, 7, day, previous};
        for(int k = 0; k < PERIODS; k++) {
            t->length[k] = lengths[k];
            for(int j = 0; j < lengths[k]; j++) {
                int v = (k * 17 + j * 7 + i * 3 + j * j) % 23;
                if(k < 2) v = (j < 7 || j > 21) ? 0 : v;
                if(w->minutes == 10080)
                    v = k < 2 ? v / 9 : v * 3 / 4;
                else if(k >= 2)
                    v *= 4;
                t->bins[k][j] = j >= active[k] || j % 13 == 5 ? -1 : v;
            }
        }
    }
}

static void activate(int action)
{
    if(page == WORK || page == QUIET) {
        if(action == 0) {
            back();
            return;
        }
        if(action == 3) {
            const char * failure = editor_save();
            if(failure)
                show_notice(failure, AMBER);
            else {
                schedule_changed |= page == WORK && connected;
                bool refresh = schedule_changed && !demo;
                page         = ALARMS;
                focus        = 0;
                show_notice("设置已保存", MINT);
                if(refresh && !pending) {
                    start(QUERY);
                    return;
                }
            }
        } else
            editor_adjust(action == 1 ? -1 : 1);
        render();
        return;
    }
    if(page == SIGN_OUT) {
        if(action == 1)
            back();
        else if(!pending) {
            page      = HOME;
            focus     = 0;
            notice[0] = 0;
            start(LOGOUT);
        } else {
            show_notice("等待同步结束", AMBER);
            render();
        }
        return;
    }
    if(page == NETWORK) {
        if(action == 0)
            back();
        else if(!pending)
            check_network();
        return;
    }
    if(waiting()) {
        back();
        return;
    }
    if(pending && !demo && operation != QUERY) return;
    if(pending && !demo && page == ACCOUNT && action != 0) {
        show_notice("等待同步结束", AMBER);
        render();
        return;
    }
    if(page == TREND) {
        selected_bin = -1;
        if(action == 0) {
            back();
            return;
        }
        if(action_count == 4 && action == 1)
            window_id = 1 - window_id;
        else
            period = (period + (action == action_count - 1 ? 1 : PERIODS)) % (PERIODS + 1);
    } else if(page == ALARMS) {
        if(action == 0) {
            back();
            return;
        }
        if(action == 1) {
            if(!alert_toggle())
                show_notice("偏好保存失败", RED);
            else
                notice[0] = 0;
        } else if(action == 3 || action == 4) {
            page      = action == 3 ? WORK : QUIET;
            notice[0] = 0;
            editor_open(page == WORK, render);
        } else if(!alert_enabled())
            show_notice("请先开启声音", AMBER);
        else if(prefs_quiet(prefs_get(), time(NULL)))
            show_notice("免打扰中", AMBER);
        else
            alert_play(3);
    } else if(page == ACCOUNT) {
        if(action == 0) {
            back();
            return;
        }
        page  = HOME;
        focus = 0;
        if(action == 2) {
            check_network();
            return;
        }
        if(action == 3) {
            // Keep Cancel under the old button so a double tap is harmless.
            page      = SIGN_OUT;
            focus     = 1;
            notice[0] = 0;
            render();
            return;
        }
        if(!connected || demo)
            page = ALARMS;
        else {
            demo = true;
            make_sample(sample_id = 0);
        }
    } else if(!overview()) {
        if(action == 0) {
            start(PAIR);
            return;
        }
        if(action == 1)
            page = ACCOUNT;
        else {
            demo = true;
            make_sample(sample_id = 0);
        }
        focus = 0;
    } else {
        if(action == 0) {
            if(!demo) {
                start(QUERY);
                return;
            }
            sample_id = (sample_id + 1) % 4;
            make_sample(sample_id);
        } else if(action == 1) {
            page   = TREND;
            period = window_id = 0;
            selected_bin       = -1;
        } else if(action == 2)
            page = GLANCE;
        else if(action == 3)
            page = ALARMS;
        else if(demo) {
            back();
            return;
        } else
            page = ACCOUNT;
        focus = 0;
    }
    render();
}

static void input(lv_event_t * event)
{
    if(page == GLANCE) {
        back();
        return;
    }
    if(lv_event_get_code(event) == LV_EVENT_CLICKED) {
        lv_obj_t * target = lv_event_get_current_target(event);
        for(int i = 0; i < ACTIONS; i++) {
            if(target == buttons[i]) {
                activate(i);
                return;
            }
        }
        back();
        return;
    }
    uint32_t key = lv_event_get_key(event);
    if(page == WORK || page == QUIET) {
        switch(key) {
            case LV_KEY_LEFT: editor_move(-1); break;
            case LV_KEY_RIGHT: editor_move(1); break;
            case LV_KEY_UP: editor_adjust(1); break;
            case LV_KEY_DOWN: editor_adjust(-1); break;
            case LV_KEY_ENTER: activate(3); return;
            case LV_KEY_ESC: back(); return;
            default: return;
        }
        notice[0] = 0;
        render();
        return;
    }
    if(page == TREND && period && bin_count > 0 && (key == LV_KEY_UP || key == LV_KEY_DOWN)) {
        int direction = key == LV_KEY_UP ? -1 : 1;
        if(selected_bin < 0)
            selected_bin = direction == 1 ? 0 : bin_count - 1;
        else
            selected_bin = (selected_bin + direction + bin_count) % bin_count;
        render();
        return;
    }
    switch(key) {
        case LV_KEY_UP:
        case LV_KEY_LEFT: focus = (focus + action_count - 1) % action_count; break;
        case LV_KEY_DOWN:
        case LV_KEY_RIGHT: focus = (focus + 1) % action_count; break;
        case LV_KEY_ENTER: activate(focus); return;
        case LV_KEY_ESC: back(); return;
        default: return;
    }
    paint_actions();
}

lv_obj_t * pgs_app_quota_init(lv_obj_t * obj, lv_group_t * group, void (*key_cb)(uint32_t))
{
    leave           = key_cb;
    lv_obj_t * root = quota_box(obj, 0, 0, 536, 240, 0, BACKGROUND);
    lv_group_add_obj(group, root);
    lv_obj_add_event_cb(root, input, LV_EVENT_KEY, NULL);
    lv_obj_t * exit_button = quota_box(root, 4, 2, 40, 40, 12, BACKGROUND);
    lv_obj_add_flag(exit_button, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_add_event_cb(exit_button, input, LV_EVENT_CLICKED, NULL);
    quota_label(exit_button, LV_SYMBOL_LEFT, &lv_font_montserrat_18, MUTED, LV_ALIGN_CENTER, 0, 0);
    quota_label(root, "ChatGPT", &lv_font_montserrat_22, WHITE, LV_ALIGN_TOP_LEFT, 47, 9);
    product = quota_box(root, 162, 9, 77, 26, 9, 0x183e3d);
    quota_label(product, "Codex", &lv_font_montserrat_16, MINT, LV_ALIGN_CENTER, 0, 0);
    plan_badge  = quota_box(root, 151, 4, 42, 20, 7, TRACK);
    plan_text   = quota_label(plan_badge, "", &lv_font_montserrat_14, SKY, LV_ALIGN_CENTER, 0, 0);
    status_text = quota_label(root, "", base_font_16, MUTED, LV_ALIGN_TOP_RIGHT, -20, 11);
    dot         = quota_box(root, 0, 0, 8, 8, 4, MINT);
    body        = quota_box(root, 13, 45, 510, 134, 0, BACKGROUND);
    for(int i = 0; i < ACTIONS; i++) {
        buttons[i] = quota_box(root, 13 + i * 173, 188, 164, 43, 13, PANEL);
        lv_obj_add_flag(buttons[i], LV_OBJ_FLAG_CLICKABLE);
        lv_obj_add_event_cb(buttons[i], input, LV_EVENT_CLICKED, NULL);
        icons[i]    = quota_label(buttons[i], "", &lv_font_montserrat_16, WHITE, LV_ALIGN_CENTER, -44, 0);
        captions[i] = quota_label(buttons[i], "", base_font_16, WHITE, LV_ALIGN_CENTER, 11, 0);
    }
    glance = quota_box(root, 0, 0, 536, 240, 0, BACKGROUND);
    lv_obj_add_flag(glance, LV_OBJ_FLAG_CLICKABLE | LV_OBJ_FLAG_HIDDEN);
    lv_obj_add_event_cb(glance, input, LV_EVENT_CLICKED, NULL);
    prefs_load();
    atexit(source_cancel);
    start(QUERY);
    lv_timer_create(poll_source, 250, NULL);
    return root;
}
