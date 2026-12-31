#include "menus/apps/view.h"

#include <stdio.h>
#include <string.h>

static const char * const cache_names[] = {"已安装版本", "未安装与待更新", "旧版本", "无用缓存与残片", "全部下载缓存"};

static lv_obj_t * row(int index, int y, int height, bool focused)
{
    lv_obj_t * line = ui_box(setting_ui.body, 122, y, 402, height, 10, PANEL);
    if(focused) ui_radio_focus(line, 10);
    ui_clickable(line, ui_click_item, index);
    return line;
}

static void button(lv_obj_t * panel, int index, int x, int width, const char * title, bool focus, uint32_t color)
{
    lv_obj_t * b = ui_box(panel, x, 132, width, 39, 10, PANEL);
    if(focus) ui_radio_focus(b, 10);
    ui_center(b, title, base_font_16, color, 0, 0);
    ui_clickable(b, ui_click_item, index);
}

static lv_obj_t * centered(lv_obj_t * parent, const char * text, int y, uint32_t color, const lv_font_t * font)
{
    lv_obj_t * obj = ui_center(parent, text, font, color, 0, y);
    lv_obj_set_style_max_width(obj, 478, 0);
    lv_label_set_long_mode(obj, LV_LABEL_LONG_SCROLL_CIRCULAR);
    return obj;
}

static void dashboard(const settings_apps_t * s)
{
    lv_label_set_text(setting_ui.title, "设置  /  应用");
    int enabled = 0;
    for(int i = 0; i < s->catalog.source_count; i++) enabled += s->catalog.sources[i].enabled;
    if(s->source_notice)
        lv_label_set_text(setting_ui.status, s->source_notice);
    else if(s->load_failed)
        lv_label_set_text(setting_ui.status, "读取应用失败");
    else if(s->catalog.root)
        lv_label_set_text_fmt(setting_ui.status, "%d 个软件源已启用", enabled);
    else
        lv_label_set_text(setting_ui.status, "");
    ui_icon(setting_ui.body, setting_ui.model.home, 63, BODY_H / 2, RADIO_ICON);
    const char * labels[] = {"已安装应用", "未安装应用", "下载缓存"};
    for(int i = 0; i < 3; i++) {
        lv_obj_t * line = row(i, i * 43, 40, s->home_index == i);
        ui_text_at(line, labels[i], base_font_16, WHITE, LV_ALIGN_LEFT_MID, 16, 0);
        lv_obj_t * status = ui_text_at(line, "", base_font_14, i == 0 && (s->updates || s->backups) ? CONNECTED : MUTED,
                                       LV_ALIGN_RIGHT_MID, -38, 0);
        if(!i && s->backups)
            lv_label_set_text_fmt(status, "%d 个 · %d 个可备份", s->count - s->available, s->backups);
        else if(!i && s->updates)
            lv_label_set_text_fmt(status, "%d 个 · %d 个有更新", s->count - s->available, s->updates);
        else if(i < 2)
            lv_label_set_text_fmt(status, "%d 个", i ? s->available : s->count - s->available);
        else
            lv_label_set_text(status, "查看与清理");
        ui_text_at(line, LV_SYMBOL_RIGHT, &lv_font_montserrat_12, MUTED, LV_ALIGN_RIGHT_MID, -15, 0);
    }
    button(setting_ui.body, HOME_LOCAL, 122, 198, "本地安装", s->home_index == HOME_LOCAL, WHITE);
    button(setting_ui.body, HOME_SOURCES, 326, 198, "软件源", s->home_index == HOME_SOURCES, WHITE);
    lv_label_set_text(setting_ui.hint_enter, "进入");
}

static void source_detail(const settings_apps_t * s)
{
    const app_source_t * src = &s->catalog.sources[s->source_index - 1];
    lv_label_set_text(setting_ui.title, "软件源  /  管理");
    lv_obj_set_style_max_width(setting_ui.status, 270, 0);
    lv_label_set_text(setting_ui.status, s->source_notice ? s->source_notice : developer_badge(src->developer));
    if(!s->source_notice)
        lv_obj_set_style_text_color(setting_ui.status, lv_color_hex(src->developer ? CONNECTED : 0xff928f), 0);
    ui_icon(setting_ui.body, setting_ui.model.home, 63, BODY_H / 2, RADIO_ICON);
    const char * labels[] = {"启用软件源", "重命名", "修改仓库地址", "删除软件源"};
    for(int i = 0; i < SOURCE_ACTIONS; i++) {
        lv_obj_t * line = row(i, 44 * i, 39, s->source_action == i);
        ui_text_at(line, labels[i], base_font_16, i == SOURCE_REMOVE ? 0xff928f : WHITE, LV_ALIGN_LEFT_MID, 15, 0);
        if(i == SOURCE_SWITCH)
            ui_radio_switch(line, src->enabled, 20, 163, 0);
        else if(i == SOURCE_EDIT || i == SOURCE_RENAME) {
            const char * text = i == SOURCE_EDIT ? src->project : src->label;
            lv_obj_t * label  = ui_text_at(line, text, base_font_14, MUTED, LV_ALIGN_RIGHT_MID, -16, 0);
            lv_obj_set_style_max_width(label, 235, 0);
            lv_label_set_long_mode(label, LV_LABEL_LONG_SCROLL_CIRCULAR);
        }
    }
    lv_label_set_text(setting_ui.hint_enter, "操作");
}

static void cache(const settings_apps_t * s)
{
    char total[24];
    apps_size_text(total, (s->catalog.cache_bytes[4] + 1023) / 1024);
    lv_label_set_text(setting_ui.title, "应用  /  下载缓存");
    if(s->source_notice)
        lv_label_set_text(setting_ui.status, s->source_notice);
    else
        lv_label_set_text_fmt(setting_ui.status, "共 %s", total);
    ui_icon(setting_ui.body, setting_ui.model.home, 63, BODY_H / 2, RADIO_ICON);
    for(int i = 0; i < 5; i++) {
        lv_obj_t * line = row(i, i * 34, 33, s->cache_index == i);
        ui_text_at(line, cache_names[i], base_font_16, i == 4 ? CONNECTED : WHITE, LV_ALIGN_LEFT_MID, 15, 0);
        char size[24];
        apps_size_text(size, (s->catalog.cache_bytes[i] + 1023) / 1024);
        lv_label_set_text_fmt(ui_text_at(line, "", base_font_14, MUTED, LV_ALIGN_RIGHT_MID, -16, 0), "%d 个文件 · %s",
                              s->catalog.cache_count[i], size);
    }
    lv_label_set_text(setting_ui.hint_enter, "清理");
}

static void confirm_management(const settings_apps_t * s)
{
    bool remove = s->screen == APPS_REMOVE;
    lv_label_set_text(setting_ui.title, remove ? "软件源  /  删除" : "下载缓存  /  清理");
    lv_label_set_text(setting_ui.status, "");
    lv_obj_t * panel = ui_box(setting_ui.body, 12, 0, 512, 124, 12, PANEL);
    lv_obj_t * title = centered(panel, "", -29, WHITE, base_font_18);
    if(remove) {
        const app_source_t * src = &s->catalog.sources[s->source_index - 1];
        lv_label_set_text_fmt(title, "删除软件源「%s」？", src->label);
        centered(panel, src->id, 0, CONNECTED, base_font_14);
        centered(panel, "已安装应用及用户配置会保留", 28, MUTED, base_font_14);
    } else {
        char size[24];
        apps_size_text(size, (s->catalog.cache_bytes[s->cache_index] + 1023) / 1024);
        lv_label_set_text_fmt(title, "清理「%s」？", cache_names[s->cache_index]);
        lv_label_set_text_fmt(centered(panel, "", 0, CONNECTED, base_font_16), "预计释放 %s", size);
        centered(panel, "仅删除下载缓存，保留应用、回滚副本和本地安装包", 30, MUTED, base_font_14);
    }
    button(setting_ui.body, APP_CANCEL, 12, 253, "取消", s->confirm == APP_CANCEL, WHITE);
    button(setting_ui.body, APP_PROCEED, 271, 253, remove ? "确认删除" : "确认清理", s->confirm == APP_PROCEED,
           0xff928f);
    lv_label_set_text(setting_ui.hint_enter, "确认");
    lv_label_set_text(setting_ui.hint_back, "取消");
}

void apps_manage_show(const settings_apps_t * s)
{
    if(s->screen == APPS_HOME)
        dashboard(s);
    else if(s->screen == APPS_SOURCE_DETAIL)
        source_detail(s);
    else if(s->screen == APPS_CACHE)
        cache(s);
    else
        confirm_management(s);
}

/* Use the signed source ID, not a user-defined alias. The entire digest stays
 * pinned for the worker; the prefix helps distinguish same-version builds. */
static void provenance(lv_obj_t * panel, const char * source, const char * digest, bool unofficial)
{
    char text[160];
    snprintf(text, sizeof(text), "%s来源：%s  ·  SHA-256  %.12s…", unofficial ? "非官方" : "", source, digest);
    centered(panel, text, 13, unofficial ? 0xff928f : CONNECTED, base_font_14);
}

static const char * deploy_review(const settings_apps_t * s, const app_record_t * app, lv_obj_t * panel)
{
    const package_plan_t * plan = &s->catalog.plan;
    bool remove                 = s->action == APP_UNINSTALL;
    lv_label_set_text_fmt(setting_ui.title, "应用  /  %s", app_operations[s->action].name);
    lv_label_set_text(setting_ui.status,
                      plan->exit_app ? "将退出前台应用，未保存的进度可能丢失" : "本机操作 · 无需联网");
    if(plan->exit_app) lv_obj_set_style_text_color(setting_ui.status, lv_color_hex(0xff928f), 0);
    lv_label_set_text_fmt(centered(panel, "", -43, WHITE, base_font_18), "%s  ·  %s", app->name, plan->id);
    lv_obj_t * change = centered(panel, "", -13, WHITE, base_font_16);
    if(remove)
        lv_label_set_text_fmt(change, "移除%s v%s 和回滚副本", plan->system ? "系统应用" : "应用", plan->current);
    else if(!strcmp(plan->current, plan->version))
        lv_label_set_text_fmt(change, "切换至另一份 v%s", plan->version);
    else
        lv_label_set_text_fmt(change, "%s v%s  至  v%s", plan->downgrade ? "降级" : "切换", plan->current,
                              plan->version);
    provenance(panel, plan->source, plan->digest, plan->unofficial);
    centered(panel, remove ? "保留个人数据和共享运行库" : "保留个人数据，旧版可能无法读取新版存档", 40,
             remove || plan->downgrade ? 0xff928f : MUTED, base_font_14);
    return remove ? "确认卸载" : s->action == APP_RESTORE ? "确认恢复正式版" : "确认回滚";
}

static const char * install_review(const settings_apps_t * s, const app_record_t * app, lv_obj_t * panel)
{
    const local_app_t * local   = s->screen == APPS_LOCAL_CONFIRM ? &s->catalog.local[s->local_index] : NULL;
    const app_offer_t * offer   = local ? NULL : app->offer;
    const package_plan_t * plan = &s->catalog.plan;
    const char * source         = plan->source;
    const char * version        = plan->version;
    const char * current        = plan->current;
    const char * saved          = plan->backup_current;
    bool backup                 = plan->backup_only;
    bool older                  = plan->downgrade;
    bool other                  = strcmp(source, "official") != 0;
    bool iteration              = !strcmp(current, version) && strstr(version, "-dev");
    const char * action         = backup          ? (*saved ? "更新正式版备份" : "保存正式版备份")
                                  : !*current     ? "安装"
                                  : older         ? "降级"
                                  : iteration     ? "更换开发版"
                                  : local         ? "更换版本"
                                  : offer->update ? "更新"
                                                  : "切换来源";
    lv_label_set_text_fmt(setting_ui.title, "%s  /  %s", local ? "本地" : "应用", action);
    if(local) {
        lv_obj_set_style_max_width(setting_ui.status, 272, 0);
        lv_label_set_text(setting_ui.status, local->file);
    } else {
        char size[24];
        apps_size_text(size, offer->download_kib);
        lv_label_set_text_fmt(setting_ui.status, "%s · %s", offer->cached ? "已下载" : "安装包", size);
    }

    lv_label_set_text_fmt(centered(panel, "", -43, WHITE, base_font_18), "%s  ·  %s", local ? local->name : app->name,
                          local ? local->id : app->id);
    lv_obj_t * change = centered(panel, "", -13, WHITE, base_font_16);
    const char * from = backup ? saved : current;
    if(iteration)
        lv_label_set_text_fmt(change, "同版本不同内容  ·  v%s", version);
    else if(*from)
        lv_label_set_text_fmt(change, "%s %s v%s  至  v%s", backup ? "原备份" : "当前",
                              backup ? plan->backup_source : plan->active_source, from, version);
    else
        lv_label_set_text_fmt(change, "%s v%s", backup ? "首次备份" : "安装", version);
    const developer_t * developer = developer_lookup(plan->publisher);
    /* Keep the warning still, even if the signed source ID needs to scroll. */
    lv_obj_t * signer = ui_text_at(panel, developer_badge(developer), base_font_14, developer ? CONNECTED : 0xff928f,
                                   LV_ALIGN_LEFT_MID, 18, 13);
    lv_obj_set_style_max_width(signer, 185, 0);
    lv_label_set_long_mode(signer, LV_LABEL_LONG_SCROLL_CIRCULAR);
    lv_obj_t * origin = ui_text_at(panel, "", base_font_14, MUTED, LV_ALIGN_RIGHT_MID, -18, 13);
    lv_obj_set_style_max_width(origin, 278, 0);
    lv_label_set_long_mode(origin, LV_LABEL_LONG_SCROLL_CIRCULAR);
    lv_label_set_text_fmt(origin, "%s来源：%s  ·  SHA-256 %.12s…", other ? "非官方" : "", source, plan->digest);
    if(plan->install_runtime) lv_label_set_text(setting_ui.status, "将同时安装配套运行库");
    if(backup) {
        const char * warning = older ? "将降级并替换原备份" : *saved ? "原备份将被替换" : "不切换应用";
        lv_label_set_text_fmt(centered(panel, "", 40, *saved ? 0xff928f : MUTED, base_font_14), "%s，仍使用开发版 v%s",
                              warning, current);
        return older ? "确认降级备份" : *saved ? "确认替换备份" : "确认保存备份";
    }
    centered(panel,
             plan->replace_previous
                 ? (older ? "降级并覆盖回滚副本，请先备份数据" : "将覆盖上一次回滚副本，保留个人数据")
             : older      ? "降级可能导致数据不兼容，请先备份"
             : !developer ? "未认证的应用可运行本机代码，仅在信任发布者时安装"
             : other      ? "开发者身份已核对，非官方软件仍需自行确认安全"
                          : "安装后下次启动生效，保留用户配置",
             40, other || older || plan->replace_previous ? 0xff928f : MUTED, base_font_14);
    return !*current            ? "确认安装"
           : older              ? "确认降级"
           : local || iteration ? "确认更换"
           : offer->update      ? "确认更新"
                                : "确认换源";
}

void apps_package_confirm(const settings_apps_t * s, const app_record_t * app)
{
    bool local          = s->screen == APPS_LOCAL_CONFIRM;
    bool download       = !local && s->action == APP_UPDATE;
    lv_obj_t * panel    = ui_box(setting_ui.body, 12, 0, 512, 124, 12, PANEL);
    const char * action = local || download ? install_review(s, app, panel) : deploy_review(s, app, panel);
    int width           = download ? 166 : 253;
    button(setting_ui.body, APP_CANCEL, 12, width, "取消", s->confirm == APP_CANCEL, WHITE);
    if(download)
        button(setting_ui.body, APP_DOWNLOAD_ONLY, 185, 166, app->offer->cached ? "校验缓存" : "仅下载",
               s->confirm == APP_DOWNLOAD_ONLY, WHITE);
    button(setting_ui.body, APP_PROCEED, 524 - width, width, action, s->confirm == APP_PROCEED,
           !local && s->action == APP_UNINSTALL ? 0xff928f : CONNECTED);
    lv_label_set_text(setting_ui.hint_enter, "确认");
    lv_label_set_text(setting_ui.hint_back, "取消");
}
