#include "settings_model.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static const char * summary(const settings_model_t * m, char scratch[SETTINGS_SUMMARY_SIZE])
{
    const settings_apps_t * s = &m->apps;
    if(s->load_failed) return "无法读取应用列表";
    if(!s->count) return "暂无应用";
    if(s->available)
        snprintf(scratch, SETTINGS_SUMMARY_SIZE, "%d 已安装 · %d 可安装", s->count - s->available, s->available);
    else if(s->backups)
        snprintf(scratch, SETTINGS_SUMMARY_SIZE, "%d 个应用 · %d 个可备份", s->count, s->backups);
    else if(s->updates)
        snprintf(scratch, SETTINGS_SUMMARY_SIZE, "%d 个应用 · %d 个可更新", s->count, s->updates);
    else
        snprintf(scratch, SETTINGS_SUMMARY_SIZE, "%d 个应用", s->count);
    return scratch;
}

const app_record_t * apps_selected(const settings_apps_t * s)
{
    if(s->selected < 0 || s->selected >= s->catalog.count) return NULL;
    return &s->catalog.items[s->selected];
}

bool apps_matches(const settings_apps_t * s, int index)
{
    return index >= 0 && index < s->catalog.count && !s->catalog.items[index].removed &&
           s->catalog.items[index].available == s->browsing_new;
}

int apps_list_count(const settings_apps_t * s)
{
    return s->browsing_new ? s->available : s->count - s->available;
}

static void follow_focus(settings_apps_t * s)
{
    int row = 0;
    for(int i = 0; i < s->selected; i++) row += apps_matches(s, i);
    if(row < s->top) s->top = row;
    if(row >= s->top + APPS_VISIBLE) s->top = row - APPS_VISIBLE + 1;
    if(s->top > apps_list_count(s) - APPS_VISIBLE) s->top = apps_list_count(s) - APPS_VISIBLE;
    if(s->top < 0) s->top = 0;
}

void apps_open_list(settings_apps_t * s, bool available)
{
    bool restore     = s->screen == APPS_HOME;
    s->screen        = APPS_LIST;
    s->source_notice = NULL;
    s->browsing_new  = available;
    s->home_index    = available ? HOME_AVAILABLE : HOME_INSTALLED;
    if(restore && *s->previous_id[available]) {
        for(int i = 0; i < s->catalog.count; i++)
            if(apps_matches(s, i) && !strcmp(s->catalog.items[i].id, s->previous_id[available])) {
                s->selected = i;
                break;
            }
    }
    if(!apps_matches(s, s->selected)) {
        s->selected = -1;
        for(int i = 0; i < s->catalog.count; i++)
            if(apps_matches(s, i)) {
                s->selected = i;
                break;
            }
    }
    follow_focus(s);
}

void apps_scroll(settings_apps_t * s, int rows)
{
    if(s->job != PKG_IDLE || s->screen != APPS_LIST || apps_list_count(s) <= APPS_VISIBLE || !rows) return;
    if(!apps_matches(s, s->selected)) {
        apps_open_list(s, s->browsing_new);
        return;
    }
    /* Preserve the highlighted line's position within the window. Do not
     * wrap around at the ends as we do for individual arrow key presses. */
    if(rows < -s->top) rows = -s->top;
    int last = apps_list_count(s) - APPS_VISIBLE;
    if(rows > last - s->top) rows = last - s->top;
    s->top += rows;
    int direction = rows < 0 ? -1 : 1;
    while(rows) {
        s->selected += direction;
        if(apps_matches(s, s->selected)) rows -= direction;
    }
}

void apps_recount(settings_apps_t * s)
{
    s->count = s->updates = s->backups = s->available = 0;
    for(int i = 0; i < s->catalog.count; i++) {
        const app_record_t * app = &s->catalog.items[i];
        if(app->removed) continue;
        s->count++;
        if(app->available)
            s->available++;
        else {
            if(app->update_version) s->updates++;
            if(app->backup_available) s->backups++;
        }
    }
}

void apps_release(settings_model_t * m)
{
    if(m->backend->apps && m->backend->apps->release) m->backend->apps->release(&m->apps.catalog);
    memset(&m->apps, 0, sizeof(m->apps));
    m->apps.selected = -1;
}

bool apps_load(settings_model_t * m, const char * share)
{
    apps_release(m);
    settings_apps_t * s            = &m->apps;
    const apps_backend_t * backend = m->backend->apps;
    s->load_failed                 = !backend || !backend->load || !share || !backend->load(&s->catalog, share);
    if(s->load_failed) return false;
    apps_recount(s);
    for(int i = 0; i < s->catalog.count; i++) {
        if(s->catalog.items[i].removed) continue;
        s->selected = i;
        break;
    }
    return true;
}

bool apps_reload(settings_model_t * m)
{
    settings_apps_t * s   = &m->apps;
    app_catalog_t * fresh = calloc(1, sizeof(*fresh));
    if(!fresh) return false;
    const apps_backend_t * backend = m->backend->apps;
    char path[768];
    int n = snprintf(path, sizeof(path), "%s/usr/lib/pgs", s->catalog.root);
    if(n < 0 || (size_t)n >= sizeof(path) || !backend->load(fresh, path)) {
        free(fresh);
        return false;
    }
    const app_record_t * old = apps_selected(s);
    int selected             = -1;
    for(int i = 0; old && i < fresh->count; i++)
        if(!strcmp(old->id, fresh->items[i].id)) selected = i;
    backend->release(&s->catalog);
    s->catalog = *fresh;
    free(fresh);
    s->selected    = selected;
    s->local_index = 0;
    if(s->source_index > s->catalog.source_count) s->source_index = s->catalog.source_count;
    apps_recount(s);
    follow_focus(s);
    return true;
}

bool apps_action_enabled(const settings_model_t * m, int action)
{
    const app_record_t * app = apps_selected(&m->apps);
    if(!app || app->removed || !m->backend->apps || !m->backend->apps->apply) return false;
    if(app->available && action != APP_UPDATE) return false;
    switch(action) {
        case APP_UPDATE: return app->offer_count > 0 || app->update_version != NULL;
        case APP_ROLLBACK:
            return *app->rollback_version &&
                   (!m->apps.catalog.root || (app->inventoried && !app->original_error && *app->rollback_pick));
        case APP_RESTORE:
            return app->inventoried && !app->original_error && *app->restore_pick && *app->original_version;
        case APP_UNINSTALL:
            return app->inventoried && !app->original_error && !*app->original_version && *app->uninstall_pick &&
                   strcmp(app->id, "menu") && strcmp(app->id, "setting");
        case APP_CLEAR_DATA: return app->can_clear_config;
        default: return false;
    }
}

static void move_action(settings_model_t * m, int direction)
{
    for(int i = 0; i < APP_ACTION_COUNT; i++) {
        m->apps.action = settings_cycle(m->apps.action, APP_ACTION_COUNT, direction);
        if(apps_action_enabled(m, m->apps.action)) return;
    }
}

void apps_return(settings_model_t * m)
{
    settings_apps_t * s      = &m->apps;
    const app_record_t * app = apps_selected(s);
    if(!app || app->removed) {
        int i = s->selected;
        while(i < s->catalog.count && !apps_matches(s, i)) i++;
        if(i == s->catalog.count) {
            do {
                i--;
            } while(i >= 0 && !apps_matches(s, i));
        }
        s->selected = i;
        apps_open_list(s, s->browsing_new);
    } else {
        if(s->screen == APPS_DONE && (s->action == APP_ROLLBACK || s->action == APP_RESTORE)) s->action = APP_UPDATE;
        s->screen = APPS_DETAIL;
        if(!apps_action_enabled(m, s->action)) move_action(m, 1);
    }
}

static void enter(settings_model_t * m)
{
    m->apps.screen        = APPS_HOME;
    m->apps.source_notice = NULL;
    if(m->apps.catalog.root) apps_reload(m);
}

static bool select_item(settings_model_t * m, int index)
{
    settings_apps_t * s = &m->apps;
    if(s->job != PKG_IDLE) return false;
    const app_record_t * selected = apps_selected(s);
    switch(s->screen) {
        case APPS_HOME:
            if(index < 0 || index >= APP_HOME_COUNT) return false;
            s->home_index = index;
            return true;
        case APPS_VERSIONS:
            if(!selected || index < 0 || index >= selected->offer_count) return false;
            s->version_index = index;
            return true;
        case APPS_SOURCE_DETAIL:
            if(index < 0 || index >= SOURCE_ACTIONS) return false;
            s->source_action = index;
            return true;
        case APPS_CACHE:
            if(index < 0 || index >= 5) return false;
            s->cache_index = index;
            return true;
        case APPS_SOURCES:
            s->toggle_source = index >= SOURCE_TOGGLE_BASE && index < SOURCE_TOGGLE_BASE + s->catalog.source_count;
            if(s->toggle_source) index = index - SOURCE_TOGGLE_BASE + 1;
            if(index < 0 || index > s->catalog.source_count + 1) return false;
            s->source_index = index;
            return true;
        case APPS_LOCAL:
            if(index < 0 || index >= s->catalog.local_count) return false;
            s->local_index = index;
            return true;
        case APPS_LIST: {
            if(index < APP_ROW_BASE) return false;
            int id = index - APP_ROW_BASE;
            if(!apps_matches(s, id)) return false;
            s->selected = id;
            follow_focus(s);
            return true;
        }
        case APPS_DETAIL:
            if(!apps_action_enabled(m, index)) return false;
            s->action = index;
            return true;
        case APPS_CLEAN:
        case APPS_REMOVE:
        case APPS_TRUST:
        case APPS_LOCAL_CONFIRM:
        case APPS_CONFIRM:
            if(index != APP_CANCEL && index != APP_PROCEED &&
               !(s->screen == APPS_CONFIRM && s->action == APP_UPDATE && selected && selected->offer &&
                 index == APP_DOWNLOAD_ONLY))
                return false;
            s->confirm = index;
            return true;
        default: return false;
    }
}

void apps_start_job(settings_model_t * m, package_job_t job, int index)
{
    settings_apps_t * s = &m->apps;
    s->source_notice    = NULL;
    if(s->job != PKG_IDLE) return;
    if(m->backend->apps->start && m->backend->apps->poll && m->backend->apps->start(&s->catalog, job, index))
        s->job = job;
    else
        s->source_notice = apps_error(s->catalog.error);
}

static void local_input(settings_model_t * m, settings_key_t key)
{
    settings_apps_t * s = &m->apps;
    int count           = s->catalog.local_count;
    s->source_notice    = NULL;
    if(key == NAV_BACK)
        s->screen = APPS_HOME;
    else if(count && (key == NAV_UP || key == NAV_DOWN))
        s->local_index = settings_cycle(s->local_index, count, key == NAV_UP ? -1 : 1);
    else if(count && key == NAV_ENTER) {
        const local_app_t * app = &s->catalog.local[s->local_index];
        if(app->unsafe || app->conflict) {
            s->source_notice = app->unsafe ? apps_error(PKG_ERR_UNSUPPORTED) : "同版本内容冲突，不能覆盖";
            return;
        }
        switch(app->status) {
            case LOCAL_READY:
                s->action = APP_UPDATE;
                apps_start_job(m, PKG_LOCAL_PLAN, s->local_index);
                break;
            case LOCAL_OLD: s->source_notice = app->backup_only ? "已备份此版本" : "已安装此版本"; break;
            case LOCAL_MISSING_LIB: s->source_notice = "请将配套 .pgslib 放在同一目录"; break;
            default: s->source_notice = "请检查签名、软件源或配套清单"; break;
        }
    }
}

static void provider_confirm(settings_model_t * m, settings_key_t key)
{
    settings_apps_t * s = &m->apps;
    bool local          = s->screen == APPS_LOCAL_CONFIRM;
    if(key == NAV_BACK || (key == NAV_ENTER && s->confirm == APP_CANCEL)) {
        if(local) s->catalog.plan = (package_plan_t){0};
        s->screen = local ? APPS_LOCAL : APPS_GITHUB;
    } else if(key == NAV_ENTER) {
        s->screen = local ? APPS_LOCAL : APPS_SOURCES;
        if(local)
            apps_install(m, true);
        else
            apps_start_job(m, PKG_GITHUB_ADD, 0);
    } else
        s->confirm = (key == NAV_LEFT || key == NAV_UP) ? APP_CANCEL : APP_PROCEED;
}

static bool input(settings_model_t * m, settings_key_t key)
{
    settings_apps_t * s = &m->apps;
    s->local_installed  = false;
    if(s->job != PKG_IDLE) {
        if(key == NAV_BACK && apps_job_cancellable(s)) s->cancelling = true;
        return true;
    }
    if(key == NAV_SCAN) {
        if(s->screen == APPS_LOCAL) {
            s->local_index = 0;
            apps_start_job(m, PKG_LOCAL_SCAN, 0);
        } else if(s->screen == APPS_HOME || s->screen == APPS_LIST) {
            s->home_index = HOME_SOURCES;
            s->screen     = APPS_HOME;
            return apps_manage_input(m, NAV_ENTER);
        } else if(s->screen == APPS_CACHE)
            apps_start_job(m, PKG_CACHE_SCAN, 0);
        return true;
    }
    const app_record_t * selected = apps_selected(s);
    if((s->screen == APPS_VERSIONS || s->screen == APPS_DETAIL || s->screen == APPS_CONFIRM) &&
       (!selected || selected->removed)) {
        apps_open_list(s, s->browsing_new);
        return true;
    }
    switch(s->screen) {
        case APPS_LOCAL: local_input(m, key); break;
        case APPS_LOCAL_CONFIRM:
        case APPS_TRUST: provider_confirm(m, key); break;
        case APPS_GITHUB:
            if(key == NAV_BACK) {
                s->screen        = *s->catalog.replace ? APPS_SOURCE_DETAIL : APPS_SOURCES;
                s->source_notice = NULL;
            } else if(key == NAV_ENTER) {
                if(!s->catalog.project[0])
                    s->source_notice = "请输入项目地址";
                else
                    apps_start_job(m, PKG_GITHUB_CHECK, 0);
            }
            break;
        case APPS_VERSIONS: {
            if(!selected->offers || s->version_index < 0 || s->version_index >= selected->offer_count) {
                apps_open_list(s, s->browsing_new);
                break;
            }
            app_record_t * app = &s->catalog.items[s->selected];
            s->source_notice   = NULL;
            if(key == NAV_BACK)
                s->screen = app->available ? APPS_LIST : APPS_DETAIL;
            else if(key == NAV_ENTER) {
                app->offer = &app->offers[s->version_index];
                if(app->offer->unsafe || app->offer->conflict || app->offer->current) {
                    s->source_notice = app->offer->unsafe        ? apps_error(PKG_ERR_UNSUPPORTED)
                                       : app->offer->conflict    ? "同版本内容冲突，不能覆盖"
                                       : app->offer->backup_only ? "已备份此版本"
                                                                 : "已安装此版本";
                    break;
                }
                s->action     = APP_UPDATE;
                s->installing = app->available;
                apps_start_job(m, PKG_INSTALL_PLAN, s->selected);
            } else
                s->version_index =
                    settings_cycle(s->version_index, app->offer_count, key == NAV_UP || key == NAV_LEFT ? -1 : 1);
            break;
        }
        case APPS_LIST:
            s->source_notice = NULL;
            if(key == NAV_BACK || key == NAV_LEFT) {
                if(selected) snprintf(s->previous_id[s->browsing_new], sizeof(s->previous_id[0]), "%s", selected->id);
                s->screen = APPS_HOME;
                break;
            }
            if(!apps_list_count(s)) break;
            if(!selected || !apps_matches(s, s->selected)) {
                /* Repair stale focus without applying the event to another app. */
                apps_open_list(s, s->browsing_new);
                break;
            }
            if(key == NAV_UP || key == NAV_DOWN) {
                int direction = key == NAV_UP ? -1 : 1;
                do {
                    s->selected = settings_cycle(s->selected, s->catalog.count, direction);
                } while(!apps_matches(s, s->selected));
                follow_focus(s);
            } else if(key == NAV_ENTER || key == NAV_RIGHT) {
                apps_inspect(m);
            }
            break;
        case APPS_DETAIL:
            s->source_notice = NULL;
            if(key == NAV_BACK)
                s->screen = APPS_LIST;
            else if(key == NAV_ENTER) {
                if(apps_action_enabled(m, s->action)) {
                    const app_record_t * app = selected;
                    if(s->action == APP_UPDATE && app->offer_count) {
                        s->version_index = 0;
                        for(int i = 0; i < app->offer_count; i++)
                            if(!app->offers[i].unsafe && !app->offers[i].conflict && !app->offers[i].current &&
                               (app->offers[i].update ||
                                (app->offers[i].backup_only && !*app->offers[i].backup_current))) {
                                s->version_index = i;
                                break;
                            }
                        s->screen        = APPS_VERSIONS;
                        s->source_notice = NULL;
                        break;
                    }
                    s->installing = app->available;
                    if(s->catalog.root && s->action != APP_CLEAR_DATA) {
                        s->catalog.plan = (package_plan_t){.action = s->action};
                        apps_start_job(m, PKG_PLAN, s->selected);
                    } else {
                        s->screen  = APPS_CONFIRM;
                        s->confirm = APP_CANCEL;
                    }
                }
            } else
                move_action(m, key == NAV_LEFT || key == NAV_UP ? -1 : 1);
            break;
        case APPS_CONFIRM:
            if(key == NAV_BACK || (key == NAV_ENTER && s->confirm == APP_CANCEL)) {
                s->catalog.plan = (package_plan_t){0};
                s->screen       = s->action == APP_UPDATE && selected->offer ? APPS_VERSIONS : APPS_DETAIL;
            } else if(key == NAV_ENTER) {
                if(!apps_action_enabled(m, s->action)) {
                    apps_return(m);
                    break;
                }
                s->backup_saved = false;
                if(s->action == APP_UPDATE && selected->offer) {
                    s->download_only = s->confirm == APP_DOWNLOAD_ONLY;
                    apps_install(m, false);
                    break;
                }
                if(s->catalog.root && s->action != APP_CLEAR_DATA) {
                    apps_execute(m);
                    break;
                }
                s->stage = s->elapsed_ms = 0;
                s->screen                = APPS_RUNNING;
            } else if(s->action == APP_UPDATE && selected->offer) {
                int buttons[] = {APP_CANCEL, APP_DOWNLOAD_ONLY, APP_PROCEED};
                int pos       = s->confirm == APP_CANCEL ? 0 : s->confirm == APP_DOWNLOAD_ONLY ? 1 : 2;
                s->confirm    = buttons[settings_cycle(pos, 3, key == NAV_LEFT || key == NAV_UP ? -1 : 1)];
            } else
                s->confirm = key == NAV_LEFT || key == NAV_UP ? APP_CANCEL : APP_PROCEED;
            break;
        case APPS_RUNNING:
            if(key == NAV_BACK) s->screen = APPS_DETAIL;
            break;
        case APPS_DONE:
            if(key == NAV_BACK || key == NAV_ENTER) apps_return(m);
            break;
        default: return apps_manage_input(m, key);
    }
    return true;
}

static const settings_controller_t controller = {
    .enter = enter, .select = select_item, .input = input, .tick = apps_tick};

const settings_page_def_t apps_page = {.title = "应用", .icon = "apps", .summary = summary, .controller = &controller};
