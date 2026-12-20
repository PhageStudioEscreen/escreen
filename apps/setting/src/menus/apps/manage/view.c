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
        lv_obj_t * status =
            ui_text_at(line, "", base_font_14, i == 0 && s->updates ? CONNECTED : MUTED, LV_ALIGN_RIGHT_MID, -38, 0);
        if(!i && s->updates)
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
    lv_label_set_text(setting_ui.status, s->source_notice ? s->source_notice : src->label);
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

void apps_version_confirm(const settings_apps_t * s, const app_record_t * app)
{
    const app_offer_t * o = app->offer;
    bool other            = strcmp(o->source, "official") != 0;
    const char * action   = app->available ? "安装" : o->older ? "降级" : o->update ? "更新" : "切换来源";
    lv_label_set_text_fmt(setting_ui.title, "应用  /  %s", action);
    lv_label_set_text(setting_ui.status, o->cached ? "已下载" : "");
    lv_obj_t * panel = ui_box(setting_ui.body, 12, 0, 512, 124, 12, PANEL);
    lv_label_set_text_fmt(centered(panel, "", -40, WHITE, base_font_18), "%s   v%s", app->name, o->version);
    const char * display = apps_source_name(&s->catalog, o->source);
    bool show_id         = other && strcmp(display, o->source);
    lv_label_set_text_fmt(centered(panel, "", -10, CONNECTED, base_font_14), "来源：%s%s%s", display,
                          show_id ? "  ·  " : "", show_id ? o->source : "");
    const char * warning =
        other      ? (o->older ? "非官方源，降级可能导致数据不兼容" : "非官方源，请确认信任此发布者后再安装")
        : o->older ? "降级可能导致数据不兼容，请先备份"
                   : "安装后下次启动生效，保留用户配置";
    centered(panel, warning, 17, other || o->older ? 0xff928f : MUTED, base_font_14);
    char size[24];
    apps_size_text(size, o->download_kib);
    lv_label_set_text_fmt(centered(panel, "", 42, MUTED, base_font_14), "安装包共 %s", size);
    button(setting_ui.body, APP_CANCEL, 12, 166, "取消", s->confirm == APP_CANCEL, WHITE);
    button(setting_ui.body, APP_DOWNLOAD_ONLY, 185, 166, o->cached ? "校验缓存" : "仅下载",
           s->confirm == APP_DOWNLOAD_ONLY, WHITE);
    button(setting_ui.body, APP_PROCEED, 358, 166,
           o->older         ? "确认降级"
           : app->available ? "确认安装"
           : o->update      ? "确认更新"
                            : "确认换源",
           s->confirm == APP_PROCEED, other || o->older ? 0xff928f : CONNECTED);
    lv_label_set_text(setting_ui.hint_enter, "确认");
    lv_label_set_text(setting_ui.hint_back, "取消");
}
