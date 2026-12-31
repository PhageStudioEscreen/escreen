#include "ui/radio.h"
#include <stdio.h>
#include <string.h>
#include <time.h>

enum { GOOD = 0x77dcbe, BAD = 0xff9996, VISIBLE = 4 };

static void fit(lv_obj_t * obj, int width)
{
    lv_obj_set_style_max_width(obj, width, 0);
    lv_label_set_long_mode(obj, LV_LABEL_LONG_SCROLL_CIRCULAR);
}

static void stamp(uint64_t seconds, char out[32])
{
    time_t value = (time_t)seconds;
    struct tm date;
    if(!seconds || !localtime_r(&value, &date) || !strftime(out, 32, "%m-%d %H:%M", &date)) strcpy(out, "暂无记录");
}

static void amount(int size, char out[32])
{
    if(size < 1024)
        snprintf(out, 32, "%d B", size);
    else
        snprintf(out, 32, "%d KiB", (size + 1023) / 1024);
}

static void row(const settings_backup_t * s, int i, int y, int h, const char * label, const char * value, uint32_t tone)
{
    lv_obj_t * line = ui_box(setting_ui.body, 163, y, 361, h, 9, PANEL);
    if(s->focus == i) ui_radio_focus(line, 9);
    ui_clickable(line, ui_click_item, i);
    int w = *value ? 204 : 330;
    fit(ui_text_at(line, label, base_font_16, WHITE, LV_ALIGN_LEFT_MID, 13, 0), w);
    bool adjust = s->panel == BK_PLAN && s->draft.enabled && i >= 2 && i <= 4;
    if(adjust) {
        ui_center(line, value, base_font_16, tone, 103, 0);
        for(int k = 0; k < 2; k++) {
            lv_obj_t * arrow = ui_box(line, 221 + k * 88, (h - 30) / 2, 37, 30, 7, 0x30313c);
            ui_center(arrow, k ? LV_SYMBOL_RIGHT : LV_SYMBOL_LEFT, &lv_font_montserrat_14, WHITE, 0, 0);
            if(s->focus == i)
                ui_clickable(arrow, ui_click_key, k ? NAV_RIGHT : NAV_LEFT);
            else
                ui_clickable(arrow, ui_click_item, i);
        }
    } else
        fit(ui_text_at(line, value, base_font_14, tone, LV_ALIGN_RIGHT_MID, -12, 0), 120);
}

static void draw_row(const settings_backup_t * s, int i, int y, int h)
{
    const backup_data_t * b = s->data;
    const char *label = "", *value = "";
    uint32_t color = MUTED;
    char info[64]  = {0}, date[32];
    switch(s->panel) {
        case BK_HOME:
            if(i == 0) {
                label = "立即备份";
                value = "选择内容";
                color = GOOD;
            }
            if(i == 1) {
                label = "备份历史";
                if(b->more)
                    value = "20 份以上";
                else {
                    snprintf(info, sizeof(info), "%d 份", b->count);
                    value = info;
                }
            }
            if(i == 2) {
                label = "自动备份";
                value = b->schedule.enabled ? "已开启" : "已关闭";
                if(b->schedule.enabled) color = GOOD;
            }
            if(i == 3) {
                label = "取消待恢复任务";
                value = "重启前";
                color = CONNECTED;
            }
            break;
        case BK_PICK:
            if(!i) {
                int selected = 0;
                for(int j = 0; j < b->group_count; j++) selected += b->include[j];
                snprintf(info, sizeof(info), "已选 %d 项", selected);
                label = "创建手动备份";
                value = info;
                color = GOOD;
            } else {
                label = backup_label(b->groups[i - 1]);
                value = b->include[i - 1] ? "已选择" : "不备份";
                if(b->include[i - 1]) color = GOOD;
            }
            break;
        case BK_HISTORY:
            if(i == b->count) {
                label = "更早的备份";
                value = "下一页";
                break;
            }
            const backup_record_t * e = &b->records[i];
            if(e->damaged) {
                label = "备份无法核对";
                value = "已保留";
                color = BAD;
                break;
            }
            stamp(e->created, date);
            label = *e->name                   ? e->name
                    : !strcmp(e->kind, "auto") ? "自动备份"
                    : !strcmp(e->kind, "undo") ? "恢复前的配置"
                                               : "手动备份";
            snprintf(info, sizeof(info), "%s%s", e->locked ? "锁 · " : "", date);
            value = info;
            if(e->locked) color = GOOD;
            break;
        case BK_DETAIL:
            if(i == b->item_count) {
                label = b->records[b->selected].locked ? "取消锁定" : "始终保留";
                value = "保留策略";
            } else if(i > b->item_count) {
                label = "删除这份备份";
                value = "不可撤销";
                color = BAD;
            } else {
                label = backup_label(b->items[i].key);
                amount(b->items[i].bytes, info);
                value = info;
            }
            break;
        case BK_PLAN:
            if(i == 0) {
                label = "自动备份";
                value = s->draft.enabled ? "已开启" : "已关闭";
                if(s->draft.enabled) color = GOOD;
            } else if(i == backup_rows(s) - 1) {
                label = "保存计划";
                color = GOOD;
                value = "确认";
            } else if(i == 1) {
                label     = "执行日";
                int count = 0;
                for(int j = 0; j < 7; j++) count += (s->draft.days >> j) & 1;
                snprintf(info, sizeof(info), "每周 %d 天", count);
                value = count == 7 ? "每天" : info;
            } else {
                label = i == 2 ? "开始时间 · 小时" : i == 3 ? "开始时间 · 分钟" : "自动保留份数";
                snprintf(info, sizeof(info), "%02d",
                         i == 2   ? s->draft.minute / 60
                         : i == 3 ? s->draft.minute % 60
                                  : s->draft.keep);
                value = info;
            }
            break;
        case BK_DAYS: {
            static const char * const days[] = {"星期一", "星期二", "星期三", "星期四",
                                                "星期五", "星期六", "星期日", "完成选择"};
            label                            = days[i];
            if(i == 7)
                value = "返回计划";
            else if(s->draft.days & (1 << i)) {
                value = "已选择";
                color = GOOD;
            } else
                value = "跳过";
            break;
        }
        default: break;
    }
    row(s, i, y, h, label, value, color);
}

static void sidebar(const settings_backup_t * s)
{
    const backup_data_t * b       = s->data;
    const backup_schedule_t * cfg = s->panel == BK_PLAN ? &s->draft : &b->schedule;
    char a[64], c[64], d[64], date[32];
    const char *heading = "键盘可用空间", *value = a, *hint = c, *bottom = d;
    snprintf(a, sizeof(a), "%u MiB", (unsigned)(b->free_bytes >> 20));
    stamp(cfg->success, date);
    snprintf(c, sizeof(c), "上次自动备份");
    snprintf(d, sizeof(d), "%s", date);
    if(s->panel == BK_DETAIL) {
        heading = "已通过校验";
        amount((int)b->records[b->selected].bytes, a);
        hint   = "选择一项恢复";
        bottom = "下次开机生效";
    } else if(s->panel == BK_PICK) {
        heading = "仅保存在键盘";
        hint    = "手动备份";
        bottom  = "不会自动清理";
    } else if(s->panel == BK_PLAN || s->panel == BK_DAYS) {
        heading = "计划时间";
        snprintf(a, sizeof(a), "%02d:%02d", cfg->minute / 60, cfg->minute % 60);
        hint   = "外接供电且息屏";
        bottom = "错过只补一次";
    } else if(s->panel == BK_HISTORY) {
        heading = "备份大小";
        if(s->focus < b->count && !b->records[s->focus].damaged)
            amount((int)b->records[s->focus].bytes, a);
        else
            value = "--";
        hint   = "查看后可恢复";
        bottom = "不会自动重启";
    } else if(cfg->result) {
        hint   = "最近检查";
        bottom = cfg->result;
    }
    lv_obj_t * box = ui_box(setting_ui.body, 12, 0, 142, BODY_H, 11, 0x14212a);
    ui_clickable(box, ui_click_key, NAV_BACK);
    ui_center(box, heading, base_font_14, MUTED, 0, -59);
    ui_center(box, value, base_font_18, GOOD, 0, -30);
    ui_box(box, 13, 77, 116, 1, 0, 0x33454e);
    ui_center(box, hint, base_font_14, MUTED, 0, 11);
    fit(ui_center(box, bottom, base_font_14, WHITE, 0, 33), 132);
    int count = backup_rows(s);
    if(count > VISIBLE) {
        char page[32];
        snprintf(page, sizeof(page), "%d / %d", s->focus + 1, count);
        ui_center(box, page, base_font_14, MUTED, 0, 64);
        for(int i = 0; i < 2; i++) {
            lv_obj_t * arrow = ui_box(box, 5 + 98 * i, 135, 34, 31, 7, 0x233741);
            ui_clickable(arrow, ui_click_key, i ? NAV_DOWN : NAV_UP);
            ui_center(arrow, i ? LV_SYMBOL_DOWN : LV_SYMBOL_UP, &lv_font_montserrat_14, WHITE, 0, 0);
        }
    }
}

static void confirm(const settings_backup_t * s)
{
    const backup_data_t * b = s->data;
    const char *title = "确认操作", *note = "", *action = "确认";
    bool risk      = false;
    lv_obj_t * box = ui_box(setting_ui.body, 12, 0, 512, BODY_H, 12, PANEL);
    if(s->confirm == BK_QUEUE && s->grant < b->grant_count) {
        const backup_grant_t * g = &b->grants[s->grant];
        char first[33]           = {0};
        memcpy(first, g->fingerprint, 32);
        fit(ui_center(box, g->id, base_font_16, WHITE, 0, -68), 480);
        ui_center(box, first, base_font_16, CONNECTED, 0, -42);
        ui_center(box, g->fingerprint + 32, base_font_16, CONNECTED, 0, -20);
        fit(ui_center(box, g->scope, base_font_14, MUTED, 0, 8), 484);
        action = "已核对，继续";
    } else {
        switch(s->confirm) {
            case BK_QUEUE:
                title = backup_label(b->items[b->index].key);
                note = !strcmp(b->items[b->index].key, "sources") ? "下次开机恢复原软件源与开发者授权范围。"
                       : b->replace ? "下次开机先备份当前内容，再恢复这一项。"
                                    : "下次开机只恢复这一项，不会自动重启。";
                action = "安排恢复";
                risk   = true;
                break;
            case BK_DELETE:
                title  = "删除这份机内备份？";
                note   = "不会改变当前配置，删除后无法撤销。";
                action = "删除";
                risk   = true;
                break;
            case BK_CANCEL:
                title = "取消待恢复任务？";
                note  = "原备份仍会保留。";
                break;
            case BK_CREATE:
                title  = "创建机内备份？";
                note   = "只保存已选内容。擦除键盘会同时清空备份。";
                action = "备份";
                break;
            case BK_LOCK:
                title = b->records[b->selected].locked ? "解除锁定？" : "始终保留这份备份？";
                note = !strcmp(b->records[b->selected].kind, "auto") ? "未锁定的自动备份会按设置的份数清理。"
                                                                     : "锁定可防止误删，这份备份不参与自动清理。";
                break;
            case BK_SAVE:
                title  = b->schedule.enabled ? "保存自动备份计划？" : "关闭自动备份？";
                note   = b->schedule.enabled ? "保存偏好和存档，不含无线网络及软件源授权。" : "现有备份不会删除。";
                action = "保存";
                break;
            default: break;
        }
        fit(ui_center(box, title, base_font_18, WHITE, 0, -52), 476);
        ui_center(box, note, base_font_16, MUTED, 0, -9);
    }
    for(int i = 0; i < 2; i++) {
        lv_obj_t * button = ui_box(box, 14 + 247 * i, 118, 237, 41, 9, 0x292a34);
        if(i == s->focus) ui_radio_focus(button, 9);
        ui_clickable(button, ui_click_item, i);
        ui_center(button, i ? action : "取消", base_font_16, i && risk ? BAD : WHITE, 0, 0);
    }
    lv_label_set_text(setting_ui.hint_enter, "确认");
}

static void show(void)
{
    const settings_backup_t * s        = &setting_ui.model.backup;
    const backup_data_t * b            = s->data;
    static const char * const titles[] = {"备份与恢复", "选择备份内容", "备份历史", "备份内容",
                                          "自动备份",   "执行日",       "核对操作", "备份与恢复"};
    lv_label_set_text_fmt(setting_ui.title, "更多设置  /  %s", titles[s->panel]);
    const char * status = s->notice;
    if(!status && b && s->panel == BK_HOME)
        status = b->restore ? b->restore : b->invalid ? "部分项目无法读取" : "机内备份";
    char stamp_text[48];
    if(s->panel == BK_CONFIRM && s->confirm == BK_QUEUE && s->grant < b->grant_count) {
        snprintf(stamp_text, sizeof(stamp_text), "公钥 %d / %d", s->grant + 1, b->grant_count);
        status = stamp_text;
    } else if(s->panel == BK_CONFIRM && (s->confirm == BK_QUEUE || s->confirm == BK_DELETE || s->confirm == BK_LOCK)) {
        stamp(b->records[b->selected].created, stamp_text);
        status = stamp_text;
    }
    lv_label_set_text(setting_ui.status, status ? status : "");
    lv_label_set_text(setting_ui.hint_enter, "选择");
    if(b && b->job) {
        lv_label_set_text(setting_ui.status, "");
        ui_center(setting_ui.body,
                  b->op == BK_VERIFY   ? "正在校验备份…"
                  : b->op >= BK_CREATE ? "正在提交，请稍候…"
                                       : "正在读取键盘…",
                  base_font_18, WHITE, 0, 10);
        lv_obj_align(ui_radio_spinner_create(setting_ui.body, 24), LV_ALIGN_CENTER, 0, -26);
        ui_footer(false, true);
    } else if(s->panel == BK_FAILED) {
        lv_label_set_text(setting_ui.status, "");
        ui_center(setting_ui.body, s->notice, base_font_18, BAD, 0, -24);
        lv_obj_t * retry = ui_box(setting_ui.body, 170, 99, 196, 45, 10, PANEL);
        ui_clickable(retry, ui_click_item, 0);
        ui_radio_focus(retry, 10);
        ui_center(retry, "重新读取", base_font_16, WHITE, 0, 0);
    } else if(s->panel == BK_CONFIRM)
        confirm(s);
    else {
        sidebar(s);
        int count = backup_rows(s), visible = count > VISIBLE ? VISIBLE : count;
        int first = s->focus < visible ? 0 : s->focus - visible + 1;
        int step  = (BODY_H + 5) / (visible < 3 ? 3 : visible);
        for(int i = 0; i < visible; i++) draw_row(s, first + i, i * step, step - 5);
        if(s->panel == BK_HISTORY && count < 3)
            ui_center(ui_box(setting_ui.body, 163, step * visible, 361, BODY_H - step * visible, 0, NO_FILL),
                      "已显示全部记录", base_font_14, MUTED, 0, 0);
        if(s->panel == BK_PLAN && s->draft.enabled && s->focus >= 2 && s->focus <= 4)
            lv_label_set_text(setting_ui.hint_nav, "调整");
    }
}
const settings_view_t backup_view = {.show = show};
