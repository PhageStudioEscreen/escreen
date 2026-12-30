#include "settings_model.h"

#include <stdio.h>
#include <string.h>

const char * apps_source_name(const app_catalog_t * catalog, const char * id)
{
    if(!id || !*id || !strcmp(id, "builtin")) return "系统内置";
    if(!strcmp(id, "official")) return "官方软件源";
    for(int i = 0; i < catalog->source_count; i++) {
        const app_source_t * src = &catalog->sources[i];
        if(!strcmp(src->id, id)) return src->label;
    }
    return id;
}

const char * apps_record_source(const app_catalog_t * catalog, const app_record_t * app)
{
    if(app->available) return apps_source_name(catalog, app->offers[0].source);
    if(!*app->origin) return app->source ? "源码预览" : "系统内置";
    for(int i = 0; i < catalog->source_count; i++)
        if(!strcmp(app->origin, catalog->sources[i].id)) return catalog->sources[i].label;
    return *app->origin_label ? app->origin_label : app->origin;
}

static void home_input(settings_model_t * m, settings_key_t key)
{
    settings_apps_t * s = &m->apps;
    int pos             = s->home_index;
    if(key == NAV_UP || key == NAV_DOWN) {
        if(pos == HOME_SOURCES && key == NAV_UP)
            pos = HOME_CACHE;
        else if(pos >= HOME_LOCAL && key == NAV_DOWN)
            pos = HOME_INSTALLED;
        else if(pos == HOME_INSTALLED && key == NAV_UP)
            pos = HOME_LOCAL;
        else
            pos += key == NAV_UP ? -1 : 1;
        s->home_index = pos;
    } else if(key == NAV_LEFT || key == NAV_RIGHT) {
        if(pos >= HOME_LOCAL)
            s->home_index = key == NAV_LEFT ? HOME_LOCAL : HOME_SOURCES;
        else if(key == NAV_RIGHT)
            home_input(m, NAV_ENTER);
    } else if(key == NAV_ENTER) {
        s->source_notice = NULL;
        if(s->catalog.root && !apps_reload(m)) {
            s->source_notice = "读取失败";
            return;
        }
        if(pos <= HOME_AVAILABLE) {
            apps_open_list(s, pos == HOME_AVAILABLE);
            if(pos == HOME_AVAILABLE && s->catalog.root && !s->available)
                s->source_notice = s->catalog.has_catalog ? "没有可安装的应用" : "暂无软件目录，请先刷新软件源";
        } else if(!s->catalog.root)
            s->source_notice = "请连接包管理测试根";
        else if(pos == HOME_CACHE) {
            s->screen      = APPS_CACHE;
            s->cache_index = 0;
            apps_start_job(m, PKG_CACHE_SCAN, 0);
        } else if(pos == HOME_LOCAL) {
            s->screen      = APPS_LOCAL;
            s->local_index = 0;
            apps_start_job(m, PKG_LOCAL_SCAN, 0);
        } else {
            s->screen       = APPS_SOURCES;
            s->source_index = 0;
        }
    }
}

static void source_input(settings_model_t * m, settings_key_t key)
{
    settings_apps_t * s = &m->apps;
    int count = s->catalog.source_count, add = count + 1;
    int idx = s->source_index - 1;
    if(key == NAV_BACK) {
        s->screen        = APPS_HOME;
        s->source_notice = NULL;
    } else if(key == NAV_UP || key == NAV_DOWN)
        s->source_index = settings_cycle(s->source_index, add + 1, key == NAV_UP ? -1 : 1);
    else if(key == NAV_LEFT || key == NAV_RIGHT)
        s->source_index = key == NAV_LEFT ? add : 0;
    else if(key == NAV_ENTER) {
        s->source_notice = NULL;
        if(s->toggle_source && idx >= 0 && idx < count) {
            s->toggle_source = false;
            apps_start_job(m, PKG_TOGGLE, idx);
        } else if(s->source_index == add) {
            if(count >= 16) {
                s->source_notice = "软件源已满";
                return;
            }
            s->screen             = APPS_GITHUB;
            s->catalog.project[0] = s->catalog.replace[0] = 0;
        } else if(idx > 0) {
            s->screen        = APPS_SOURCE_DETAIL;
            s->source_action = 0;
        } else if(idx == 0)
            apps_start_job(m, PKG_TOGGLE, 0);
        else {
            for(int i = 0; i < count; i++)
                if(s->catalog.sources[i].enabled) {
                    apps_start_job(m, PKG_REFRESH, 0);
                    return;
                }
            s->source_notice = "请先启用软件源";
        }
    }
}

static void source_detail(settings_model_t * m, settings_key_t key)
{
    settings_apps_t * s      = &m->apps;
    int idx                  = s->source_index - 1;
    const app_source_t * src = &s->catalog.sources[idx];
    s->source_notice         = NULL;
    if(key == NAV_BACK)
        s->screen = APPS_SOURCES;
    else if(key == NAV_ENTER) {
        switch(s->source_action) {
            case SOURCE_SWITCH: apps_start_job(m, PKG_TOGGLE, idx); break;
            case SOURCE_RENAME:
                strcpy(s->catalog.alias, src->label);
                s->screen = APPS_RENAME;
                break;
            case SOURCE_EDIT:
                strcpy(s->catalog.replace, src->id);
                strcpy(s->catalog.project, src->project);
                s->screen = APPS_GITHUB;
                break;
            case SOURCE_REMOVE:
                s->screen  = APPS_REMOVE;
                s->confirm = APP_CANCEL;
                break;
        }
    } else
        s->source_action = settings_cycle(s->source_action, SOURCE_ACTIONS, key == NAV_UP || key == NAV_LEFT ? -1 : 1);
}

static void cache_input(settings_model_t * m, settings_key_t key)
{
    settings_apps_t * s = &m->apps;
    s->source_notice    = NULL;
    if(key == NAV_BACK)
        s->screen = APPS_HOME;
    else if(key == NAV_ENTER) {
        if(!s->catalog.cache_count[s->cache_index])
            s->source_notice = "没有可清理的安装包";
        else {
            s->confirm = APP_CANCEL;
            s->screen  = APPS_CLEAN;
        }
    } else
        s->cache_index = settings_cycle(s->cache_index, 5, key == NAV_UP || key == NAV_LEFT ? -1 : 1);
}

bool apps_manage_input(settings_model_t * m, settings_key_t key)
{
    settings_apps_t * s = &m->apps;
    switch(s->screen) {
        case APPS_HOME:
            if(key == NAV_BACK) return false;
            home_input(m, key);
            break;
        case APPS_SOURCES: source_input(m, key); break;
        case APPS_SOURCE_DETAIL: source_detail(m, key); break;
        case APPS_RENAME:
            if(key == NAV_BACK) {
                s->screen        = APPS_SOURCE_DETAIL;
                s->source_notice = NULL;
            } else if(key == NAV_ENTER) {
                if(!*s->catalog.alias)
                    s->source_notice = "名称不能为空";
                else
                    apps_start_job(m, PKG_RENAME, s->source_index - 1);
            }
            break;
        case APPS_CACHE: cache_input(m, key); break;
        case APPS_REMOVE:
        case APPS_CLEAN: {
            bool remove = s->screen == APPS_REMOVE;
            if(key == NAV_ENTER || key == NAV_BACK) {
                s->screen = remove ? APPS_SOURCE_DETAIL : APPS_CACHE;
                if(key == NAV_ENTER && s->confirm == APP_PROCEED)
                    apps_start_job(m, remove ? PKG_REMOVE : PKG_CLEAN, remove ? s->source_index - 1 : s->cache_index);
            } else
                s->confirm = key == NAV_LEFT || key == NAV_UP ? APP_CANCEL : APP_PROCEED;
            break;
        }
        default: break;
    }
    return true;
}
