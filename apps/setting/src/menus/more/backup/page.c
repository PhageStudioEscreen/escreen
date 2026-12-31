#include "settings_model.h"
#include <stdlib.h>
#include <string.h>

const char * backup_label(const char * key)
{
    static const struct
    {
        const char *key, *label;
    } names[] = {{"system", "显示、声音与电池"}, {"clock", "时区与时间格式"},       {"proxy", "网络代理"},
                 {"wifi", "无线网络（含密码）"}, {"sources", "软件源与开发者信任"}, {"saves", "NES 游戏存档"},
                 {"app.menu", "桌面布局"},       {"app.keyboard", "键盘主题选择"},  {"app.pomodoro", "番茄钟"},
                 {"app.quota", "额度表偏好"},    {"app.nes", "NES 游戏选择"},       {"app.sushi", "寿司"},
                 {"app.flappybird", "飞鸟"},     {"app.helloworld", "HelloWorld"}};
    for(unsigned i = 0; i < sizeof(names) / sizeof(names[0]); ++i)
        if(!strcmp(names[i].key, key)) return names[i].label;
    return key;
}

void backup_close(settings_model_t * m)
{
    settings_backup_t * s = &m->backup;
    if(s->data && m->backend->backup) m->backend->backup->close(s->data);
    free(s->data);
    *s = (settings_backup_t){0};
}

static void panel(settings_backup_t * s, backup_panel_t page, int focus)
{
    s->panel  = page;
    s->focus  = focus;
    s->notice = NULL;
}

static void start(settings_model_t * m, backup_op_t op)
{
    settings_backup_t * s = &m->backup;
    backup_data_t * b     = s->data;
    s->notice             = NULL;
    if(b && m->backend->backup) {
        b->op = op;
        if(m->backend->backup->start(b)) return;
        b->op = BK_IDLE;
    }
    panel(s, BK_FAILED, 0);
    s->notice = b ? "当前系统未提供备份服务" : "内存不足";
}

static void enter(settings_model_t * m)
{
    backup_close(m);
    m->backup.data = calloc(1, sizeof(backup_data_t));
    start(m, BK_LIST);
}

static void reload(settings_model_t * m)
{
    m->backup.data->before[0] = 0;
    start(m, BK_LIST);
}

static void ask(settings_backup_t * s, backup_op_t op)
{
    s->previous = s->focus;
    s->parent   = s->panel;
    s->confirm  = op;
    s->grant    = 0;
    panel(s, BK_CONFIRM, 0);
}

static bool tick(settings_model_t * m, uint32_t elapsed)
{
    (void)elapsed;
    settings_backup_t * s = &m->backup;
    backup_data_t * b     = s->data;
    if(!b || !b->job || !m->backend->backup->poll(b)) return false;
    backup_op_t op = b->op;
    b->op          = BK_IDLE;
    if(b->error) {
        panel(s, BK_FAILED, 0);
        s->notice = b->error;
    } else if(op == BK_LIST) {
        if(*b->before && !b->count) {
            reload(m);
            return true;
        }
        const char * notice = s->notice;
        panel(s, *b->before ? BK_HISTORY : BK_HOME, 0);
        s->notice = notice;
    } else if(op == BK_VERIFY)
        panel(s, BK_DETAIL, 0);
    else if(op == BK_PREVIEW) {
        if(b->same)
            s->notice = "当前内容已相同";
        else
            ask(s, BK_QUEUE);
    } else {
        reload(m);
        if(b->job) {
            if(op == BK_CREATE)
                s->notice = "已保存到键盘";
            else if(op == BK_QUEUE)
                s->notice = "请重启键盘恢复";
            else if(op == BK_CANCEL)
                s->notice = "已取消恢复";
            else if(op == BK_SAVE)
                s->notice = "计划已保存";
            else if(op == BK_DELETE)
                s->notice = "已删除";
            else
                s->notice = "保留状态已更新";
        }
    }
    return true;
}

int backup_rows(const settings_backup_t * s)
{
    const backup_data_t * b = s->data;
    switch(s->panel) {
        case BK_HOME: return b->queued ? 4 : 3;
        case BK_HISTORY: return b->count + (b->more ? 1 : 0);
        case BK_PICK: return b->group_count + 1;
        case BK_DETAIL: return b->item_count + 1 + (!b->records[b->selected].locked && !*b->pending);
        case BK_PLAN: return s->draft.enabled ? 6 : 2;
        case BK_DAYS: return 8;
        case BK_CONFIRM: return 2;
        default: return 1;
    }
}

static bool select_row(settings_model_t * m, int index)
{
    settings_backup_t * s = &m->backup;
    if((s->data && s->data->job) || index < 0 || index >= backup_rows(s)) return false;
    s->focus = index;
    return true;
}

static void activate(settings_model_t * m)
{
    settings_backup_t * s = &m->backup;
    backup_data_t * b     = s->data;
    int i                 = s->focus;
    switch(s->panel) {
        case BK_HOME:
            if(i == 0) {
                if(!b->group_count) {
                    s->notice = "没有可备份的项目";
                    break;
                }
                for(int j = 0; j < b->group_count; j++)
                    b->include[j] = strcmp(b->groups[j], "wifi") && strcmp(b->groups[j], "sources");
                panel(s, BK_PICK, 0);
            } else if(i == 1) {
                if(!b->count) {
                    s->notice = "还没有备份";
                    break;
                }
                panel(s, BK_HISTORY, 0);
            } else if(i == 2) {
                s->draft = b->schedule;
                panel(s, BK_PLAN, 0);
            } else
                ask(s, BK_CANCEL);
            break;
        case BK_PICK:
            if(i)
                b->include[i - 1] = !b->include[i - 1];
            else {
                for(int j = 0; j < b->group_count; j++)
                    if(b->include[j]) {
                        ask(s, BK_CREATE);
                        return;
                    }
                s->notice = "请至少选择一项";
            }
            break;
        case BK_HISTORY:
            if(i == b->count) {
                strcpy(b->before, b->records[b->count - 1].id);
                start(m, BK_LIST);
            } else if(b->records[i].damaged)
                s->notice = "备份损坏，已保留";
            else {
                b->selected = i;
                start(m, BK_VERIFY);
            }
            break;
        case BK_DETAIL:
            if(i == b->item_count)
                ask(s, BK_LOCK);
            else if(i > b->item_count)
                ask(s, BK_DELETE);
            else if(*b->pending)
                s->notice = "已有待恢复项目";
            else {
                b->index = i;
                start(m, BK_PREVIEW);
            }
            break;
        case BK_PLAN:
            if(!i)
                s->draft.enabled = !s->draft.enabled;
            else if(i == backup_rows(s) - 1)
                ask(s, BK_SAVE);
            else if(i == 1)
                panel(s, BK_DAYS, 0);
            else
                s->notice = "左右键调整数值";
            break;
        case BK_DAYS:
            if(i == 7)
                panel(s, BK_PLAN, 1);
            else if(s->draft.days == (1 << i))
                s->notice = "至少保留一天";
            else
                s->draft.days ^= 1 << i;
            break;
        case BK_CONFIRM:
            if(!i)
                panel(s, s->parent, s->previous);
            else if(s->confirm == BK_QUEUE && s->grant < b->grant_count) {
                s->grant++;
                s->focus = 0;
            } else {
                if(s->confirm == BK_SAVE) b->schedule = s->draft;
                start(m, s->confirm);
            }
            break;
        case BK_FAILED: enter(m); break;
    }
}

static bool input(settings_model_t * m, settings_key_t key)
{
    settings_backup_t * s = &m->backup;
    backup_data_t * b     = s->data;
    if(b && b->job) return key != NAV_BACK || b->op >= BK_CREATE;
    if(s->panel == BK_FAILED) {
        if(key == NAV_ENTER || key == NAV_SCAN) enter(m);
        return key != NAV_BACK;
    }
    s->notice = NULL;
    if(key == NAV_BACK) {
        switch(s->panel) {
            case BK_HOME: return false;
            case BK_CONFIRM: panel(s, s->parent, s->previous); break;
            case BK_DETAIL: panel(s, BK_HISTORY, b->selected); break;
            case BK_DAYS: panel(s, BK_PLAN, 1); break;
            case BK_HISTORY:
                if(*b->before)
                    reload(m);
                else
                    panel(s, BK_HOME, 1);
                break;
            case BK_PLAN: panel(s, BK_HOME, 2); break;
            default: panel(s, BK_HOME, 0); break;
        }
    } else if(key == NAV_SCAN) {
        if(s->panel == BK_HOME || s->panel == BK_HISTORY) reload(m);
    } else if(key == NAV_ENTER)
        activate(m);
    else {
        int step = (key == NAV_UP || key == NAV_LEFT) ? -1 : 1;
        if(s->panel == BK_PLAN && s->draft.enabled && (key == NAV_LEFT || key == NAV_RIGHT) && s->focus >= 2 &&
           s->focus <= 4) {
            backup_schedule_t * d = &s->draft;
            if(s->focus == 2) d->minute = settings_cycle(d->minute / 60, 24, step) * 60 + d->minute % 60;
            if(s->focus == 3) d->minute = d->minute / 60 * 60 + settings_cycle(d->minute % 60, 60, step);
            if(s->focus == 4) d->keep = 1 + settings_cycle(d->keep - 1, 30, step);
        } else if(s->panel == BK_CONFIRM)
            s->focus = step > 0;
        else
            s->focus = settings_cycle(s->focus, backup_rows(s), step);
    }
    return true;
}

static const settings_controller_t controller = {.enter = enter, .select = select_row, .input = input, .tick = tick};
static const settings_item_t items[]          = {{.kind = ITEM_ACTION, .label = "立即备份"},
                                                 {.kind = ITEM_ACTION, .label = "备份历史"},
                                                 {.kind = ITEM_ACTION, .label = "自动备份"},
                                                 {.kind = ITEM_ACTION, .label = "取消恢复"}};
const settings_page_def_t more_backup_page    = {
       .title = "备份与恢复", .items = {&items[0], &items[1], &items[2], &items[3]}, .controller = &controller};
