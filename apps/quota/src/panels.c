#include "panels.h"
#include "preferences.h"
#include "pgs_utils.h"

#include <stdio.h>
#include <string.h>

enum {
    INK   = 0x09131e,
    PANEL = 0x132432,
    TRACK = 0x2a4051,
    WHITE = 0xf4faff,
    MUTED = 0xa4bbcc,
    MINT  = 0x5ce5be,
    SKY   = 0x80bcff,
    AMBER = 0xffc26b,
    RED   = 0xff8787
};
static quota_prefs_t draft;
static int field;
static bool work_page;
static void (*redraw)(void);

void editor_open(bool work, void (*refresh)(void))
{
    draft     = *prefs_get();
    field     = 0;
    work_page = work;
    redraw    = refresh;
}

void editor_move(int direction)
{
    int count = work_page ? 9 : 7;
    field     = (field + count + direction) % count;
}

void editor_adjust(int direction)
{
    int * clock = NULL;
    if(work_page) {
        if(field == 5) {
            /* Saturday cycles through off / weekly / alternating A or B. */
            int mode       = draft.saturday ? draft.saturday + 1 : !!(draft.days & 32);
            mode           = (mode + direction + 4) % 4;
            draft.days     = (draft.days & ~32) | (mode == 1 ? 32 : 0);
            draft.saturday = mode >= 2 ? mode - 1 : 0;
        } else if(field < 7)
            draft.days ^= 1 << field;
        else
            clock = &draft.work[field - 7];
    } else if(field == 6)
        draft.recovery = !draft.recovery;
    else if(field % 3 == 0)
        draft.quiet[field / 3] = !draft.quiet[field / 3];
    else
        clock = field % 3 == 1 ? &draft.from[field / 3] : &draft.to[field / 3];
    if(clock) {
        int range = work_page && field == 8 ? 1470 : 1440;
        *clock    = (*clock + range + 30 * direction) % range;
    }
}

const char * editor_save(void)
{
    if(!draft.days && !draft.saturday) return "至少选择一个工作日";
    if(draft.work[0] >= draft.work[1]) return "下班须晚于上班";
    for(int i = 0; i < 2; i++)
        if(draft.quiet[i] && draft.from[i] == draft.to[i]) return "起止时间不能相同";
    return prefs_save(&draft) ? NULL : "设置保存失败";
}

static void select_field(lv_event_t * event)
{
    field = (int)(intptr_t)lv_event_get_user_data(event);
    if(work_page ? field < 7 : field % 3 == 0) editor_adjust(1);
    redraw();
}

static void chip(lv_obj_t * parent, int index, int x, int y, int width, const char * name, bool on)
{
    lv_obj_t * button = quota_box(parent, x, y, width, 37, 10, on ? 0x174944 : PANEL);
    lv_obj_add_flag(button, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_add_event_cb(button, select_field, LV_EVENT_CLICKED, (void *)(intptr_t)index);
    if(index == field) {
        lv_obj_set_style_border_color(button, lv_color_hex(WHITE), 0);
        lv_obj_set_style_border_width(button, 2, 0);
    }
    quota_label(button, name, base_font_16, on ? MINT : WHITE, LV_ALIGN_CENTER, 0, 0);
}

static void time_chip(lv_obj_t * parent, int index, int x, int y, int width, const char * title, int minutes)
{
    char text[48];
    snprintf(text, sizeof(text), "%s  %02d:%02d", title, minutes / 60, minutes % 60);
    chip(parent, index, x, y, width, text, false);
}

void editor_draw(lv_obj_t * parent)
{
    if(work_page) {
        const char * days[] = {"一", "二", "三", "四", "五", "六", "日"};
        if(draft.saturday) days[5] = draft.saturday == prefs_saturday(time(NULL)) ? "本周六" : "下周六";
        quota_label(parent, "工作日", base_font_20, MINT, LV_ALIGN_TOP_LEFT, 3, 2);
        quota_label(parent, "绿色为上班日 · 周六可选隔周 · 北京时间", base_font_14, MUTED, LV_ALIGN_TOP_RIGHT, -3, 6);
        for(int i = 0; i < 7; i++)
            chip(parent, i, i * 74, 37, 66, days[i], (draft.days & (1 << i)) || (i == 5 && draft.saturday));
        time_chip(parent, 7, 0, 88, 250, "上班", draft.work[0]);
        time_chip(parent, 8, 260, 88, 250, "下班", draft.work[1]);
    } else {
        for(int i = 0; i < 2; i++) {
            int y = i * 47;
            char text[48];
            snprintf(text, sizeof(text), "免打扰 %d  %s", i + 1, draft.quiet[i] ? "开" : "关");
            chip(parent, i * 3, 0, y, 160, text, draft.quiet[i]);
            time_chip(parent, i * 3 + 1, 169, y, 166, "开始", draft.from[i]);
            time_chip(parent, i * 3 + 2, 344, y, 166, draft.from[i] > draft.to[i] ? "次日" : "结束", draft.to[i]);
        }
        chip(parent, 6, 0, 94, 210, draft.recovery ? "额度恢复提醒  开" : "额度恢复提醒  关", draft.recovery);
        quota_label(parent, "北京时间 · 免打扰期间只显示提醒", base_font_14, MUTED, LV_ALIGN_TOP_RIGHT, -2, 103);
    }
}

void points_text(char * text, size_t n, int value)
{
    if(value < 0)
        snprintf(text, n, "--");
    else if(value % 100 == 0)
        snprintf(text, n, "%d", value / 100);
    else if(value % 10 == 0)
        snprintf(text, n, "%d.%d", value / 100, value % 100 / 10);
    else
        snprintf(text, n, "%d.%02d", value / 100, value % 100);
}

void usage_speed(char * text, size_t n, const quota_window_t * w)
{
    if(w->speed[0] < 0 && w->speed[1] < 0) {
        snprintf(text, n, "正在积累消耗数据");
        return;
    }
    char a[16], b[16];
    points_text(a, sizeof(a), w->speed[0] * 100);
    points_text(b, sizeof(b), w->speed[1] * 100);
    snprintf(text, n, "近30分 %s点  ·  1小时 %s点", a, b);
}

static lv_obj_t *floating, *timers[2];
static time_t resets[2];

void glance_tick(time_t now)
{
    static const int dx[] = {-3, 0, 3, 0}, dy[] = {0, -2, 0, 2};
    int slot = (int)(now / 60) & 3;
    lv_obj_set_pos(floating, 4 + dx[slot], 3 + dy[slot]);
    for(int i = 0; i < 2; i++) {
        if(!timers[i]) continue;
        long long s = (long long)resets[i] - now;
        char text[64];
        if(!resets[i])
            strcpy(text, "重置时间未知");
        else if(s <= 0)
            strcpy(text, "等待同步");
        else if(s >= 86400)
            snprintf(text, sizeof(text), "%lld 天 %02lld 时 %02lld 分后重置", s / 86400, s / 3600 % 24, s / 60 % 60);
        else
            snprintf(text, sizeof(text), "%02lld:%02lld:%02lld 后重置", s / 3600, s / 60 % 60, s % 60);
        if(strcmp(lv_label_get_text(timers[i]), text)) lv_label_set_text(timers[i], text);
    }
}

static void bar(lv_obj_t * parent, int x, int y, int width, int value, int total, int color)
{
    quota_box(parent, x, y, width, 8, 4, TRACK);
    int used = total > 0 ? width * value / total : 0;
    if(used > 0) quota_box(parent, x, y, used > width ? width : used, 8, 4, color);
}

void glance_draw(lv_obj_t * parent, const quota_result_t * data, bool demo, const char * notice, int notice_color)
{
    time_t now = time(NULL);
    lv_obj_clean(parent);
    floating  = quota_box(parent, 4, 3, 528, 234, 0, INK);
    timers[0] = timers[1] = NULL;
    bool offline          = data->status == QUOTA_CACHED;
    bool dual             = data->count == 2;
    char text[96];
    snprintf(text, sizeof(text), "ChatGPT %s  /  Codex", data->plan);
    quota_label(floating, text, base_font_16, MUTED, LV_ALIGN_TOP_LEFT, 17, 6);
    struct tm local;
    if(demo)
        strcpy(text, "演示数据");
    else if(offline && localtime_r(&data->cached_at, &local))
        strftime(text, sizeof(text), "离线 · %m/%d %H:%M", &local);
    else if(*notice)
        snprintf(text, sizeof(text), "%s", notice);
    else if(data->status != QUOTA_OK)
        strcpy(text, "未同步");
    else
        strcpy(text, prefs_quiet(prefs_get(), now) ? "免打扰" : prefs_get()->sound ? "监测中" : "静音");
    quota_label(floating, text, base_font_16,
                offline || demo || data->status != QUOTA_OK ? AMBER
                : *notice                                   ? notice_color
                                                            : MINT,
                LV_ALIGN_TOP_RIGHT, -17, 6);
    if((data->status != QUOTA_OK && !offline) || data->count == 0) {
        quota_label(floating, "暂时无法同步 · 轻触返回", base_font_20, AMBER, LV_ALIGN_CENTER, 0, 0);
        return;
    }
    quota_box(floating, 263, 48, 1, 160, 0, TRACK);
    for(int i = 0; i < data->count; i++) {
        const quota_window_t * w = &data->windows[i];
        bool stale               = (w->reset && w->reset <= now) || (offline && !source_trace(i)->count);
        int x                    = 18 + i * 264;
        int color                = offline || stale ? MUTED : w->level >= 3 ? RED : w->level ? AMBER : i ? SKY : MINT;
        if(w->minutes == 10080)
            strcpy(text, "7 天");
        else if(w->minutes && !(w->minutes % 60))
            snprintf(text, sizeof(text), "%d 小时", w->minutes / 60);
        else if(w->minutes)
            snprintf(text, sizeof(text), "%d 分钟", w->minutes);
        else
            snprintf(text, sizeof(text), "周期 %d", i + 1);
        strcat(text, offline ? " · 上次剩余" : " · 剩余");
        quota_label(floating, text, base_font_18, WHITE, LV_ALIGN_TOP_LEFT, x, 42);
        if(stale)
            strcpy(text, "--");
        else
            snprintf(text, sizeof(text), "%d%%", w->left);
        quota_label(floating, text, &lv_font_montserrat_48, color, LV_ALIGN_TOP_LEFT, x, 66);
        bar(floating, x, 128, 227, stale ? 0 : w->left, 100, color);
        timers[i] = quota_label(floating, "", base_font_18, WHITE, LV_ALIGN_TOP_LEFT, x, 148);
        resets[i] = w->reset;
        if(stale || offline)
            strcpy(text, "等待联网同步");
        else if(dual && w->budget >= 0) {
            char amount[16], total[16];
            int free_points = LV_MAX(0, w->budget - w->spent);
            points_text(amount, sizeof(amount), free_points);
            points_text(total, sizeof(total), w->budget);
            snprintf(text, sizeof(text), "今日余 %s / %s 点", amount, total);
            bar(floating, x, 218, 227, free_points, w->budget, color);
        } else
            usage_speed(text, sizeof(text), w);
        quota_label(floating, text, base_font_16, MUTED, LV_ALIGN_TOP_LEFT, x, 188);
        if(dual) continue;
        int remaining = LV_MAX(0, w->budget - w->spent);
        if(!stale && !offline && w->budget >= 0) {
            quota_label(floating, "今日还可用 · 百分点", base_font_18, WHITE, LV_ALIGN_TOP_LEFT, 283, 42);
            points_text(text, sizeof(text), remaining);
            quota_label(floating, text, &lv_font_montserrat_48, SKY, LV_ALIGN_TOP_LEFT, 283, 66);
            bar(floating, 283, 128, 227, remaining, w->budget, SKY);
            char budget[16], spent[16];
            points_text(budget, sizeof(budget), w->budget);
            points_text(spent, sizeof(spent), w->spent);
            snprintf(text, sizeof(text), "预算 %s  ·  已用 %s", budget, spent);
            quota_label(floating, text, base_font_18, WHITE, LV_ALIGN_TOP_LEFT, 283, 148);
            if(w->reserve > w->left)
                snprintf(text, sizeof(text), "累计超原预算 %d 点", w->reserve - w->left);
            else
                snprintf(text, sizeof(text), "后续工作日预留 %d%%", w->reserve);
        } else {
            quota_label(floating, "本轮已用", base_font_18, WHITE, LV_ALIGN_TOP_LEFT, 283, 42);
            if(stale)
                strcpy(text, "--");
            else
                snprintf(text, sizeof(text), "%d%%", 100 - w->left);
            quota_label(floating, text, &lv_font_montserrat_48, SKY, LV_ALIGN_TOP_LEFT, 283, 66);
            bar(floating, 283, 128, 227, stale ? 0 : 100 - w->left, 100, SKY);
            strcpy(text, offline ? "上次采样" : "仅统计实际采样");
        }
        quota_label(floating, text, base_font_16, MUTED, LV_ALIGN_TOP_LEFT, 283, 188);
    }
    glance_tick(now);
}
