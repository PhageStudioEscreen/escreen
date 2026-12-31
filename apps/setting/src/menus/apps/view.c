#include "menus/apps/view.h"

#include <stdlib.h>
#include <string.h>

static lv_obj_t *version_label, *source_button;
static bool progress_rendered;

static void destroy(lv_event_t * event)
{
    LV_UNUSED(event);
    apps_release(&setting_ui.model);
}

static void create(lv_obj_t * root)
{
    const char * share = pgs_share_dir();
#if defined(PC_SIM) && PC_SIM
    const char * catalog = getenv("PGS_CATALOG_DIR");
    if(catalog && *catalog) share = catalog;
#endif
    apps_load(&setting_ui.model, share);
    source_button = ui_box(lv_obj_get_parent(setting_ui.title), 410, 4, 87, 27, 8, PANEL);
    ui_center(source_button, "R  扫描", base_font_14, WHITE, 0, 0);
    ui_clickable(source_button, ui_click_key, NAV_SCAN);
    lv_obj_add_flag(source_button, LV_OBJ_FLAG_HIDDEN);
    lv_obj_add_event_cb(root, destroy, LV_EVENT_DELETE, NULL);
}

static void fit(lv_obj_t * label, const char * text, const lv_font_t * font, int width, bool focused)
{
    if(lv_text_get_width(text, strlen(text), font, 0) <= width) return;
    lv_obj_set_size(label, width, lv_font_get_line_height(font));
    lv_obj_update_layout(label);
    lv_label_set_long_mode(label, focused ? LV_LABEL_LONG_SCROLL_CIRCULAR : LV_LABEL_LONG_DOT);
}

void apps_version_show(const app_record_t * app)
{
    lv_label_set_text_fmt(version_label, "v%s", app->version);
}

static void identity(const app_record_t * app)
{
    lv_obj_t * side = ui_box(setting_ui.body, 12, 0, 102, BODY_H, 0, NO_FILL);
    ui_clickable(side, ui_click_key, NAV_BACK);
    ui_file_icon(side, app->icon_path, 51, 52, 78);
    lv_obj_t * name = ui_center(side, app->name, base_font_16, WHITE, 0, 29);
    fit(name, app->name, base_font_16, 100, true);
    version_label = ui_center(side, "", base_font_14, MUTED, 0, 53);
    lv_obj_set_style_max_width(version_label, 100, 0);
    lv_label_set_long_mode(version_label, LV_LABEL_LONG_SCROLL_CIRCULAR);
    apps_version_show(app);
}

static void swipe(lv_event_t * event)
{
    static lv_point_t origin;
    lv_indev_t * pointer = lv_indev_active();
    if(!pointer || setting_ui.dirty) return;
    if(lv_event_get_code(event) == LV_EVENT_PRESSED) {
        lv_indev_get_point(pointer, &origin);
        return;
    }
    lv_point_t end;
    lv_indev_get_point(pointer, &end);
    int distance = origin.y - end.y;
    if(LV_ABS(distance) < 14 && LV_ABS(origin.x - end.x) < 14) return;
    if(LV_ABS(distance) >= 14) {
        int rows            = LV_MAX(1, (LV_ABS(distance) + 17) / 34);
        settings_apps_t * s = &setting_ui.model.apps;
        if(s->screen == APPS_VERSIONS) {
            int count        = apps_selected(s)->offer_count;
            s->version_index = LV_CLAMP(0, s->version_index + (distance > 0 ? rows : -rows), count - 1);
        } else if(s->screen == APPS_LOCAL && s->catalog.local_count > 5) {
            s->local_index = LV_CLAMP(0, s->local_index + (distance > 0 ? rows : -rows), s->catalog.local_count - 1);
        } else if(s->screen == APPS_SOURCES && s->catalog.source_count > 4) {
            int first       = LV_MAX(0, s->source_index - 4);
            first           = LV_CLAMP(0, first + (distance > 0 ? rows : -rows), s->catalog.source_count - 4);
            s->source_index = first + 4;
        } else
            apps_scroll(s, distance > 0 ? rows : -rows);
    }
    /* RELEASED precedes CLICKED. Suppress the click even at a scroll limit. */
    setting_ui.dirty = true;
}

static void list_row(lv_obj_t * panel, int index, int y, bool divider)
{
    const settings_apps_t * s = &setting_ui.model.apps;
    const app_record_t * app  = &s->catalog.items[index];
    bool selected             = s->selected == index;
    lv_obj_t * line           = ui_box(panel, 0, y, 402, 34, 0, PANEL);
    if(selected)
        ui_radio_focus(line, 10);
    else if(divider)
        ui_box(line, 13, 0, 376, 1, 0, 0x303136);
    ui_clickable(line, ui_click_item, APP_ROW_BASE + index);
    lv_obj_add_flag(line, LV_OBJ_FLAG_PRESS_LOCK);
    lv_obj_add_event_cb(line, swipe, LV_EVENT_PRESSED, NULL);
    lv_obj_add_event_cb(line, swipe, LV_EVENT_RELEASED, NULL);
    const char * origin = apps_record_source(&s->catalog, app);
    lv_obj_t * name     = ui_text_at(line, app->name, base_font_16, WHITE, LV_ALIGN_LEFT_MID, 12, 0);
    fit(name, app->name, base_font_16, 103, selected);
    lv_obj_t * release = ui_text_at(line, "", base_font_14, MUTED, LV_ALIGN_LEFT_MID, 123, 0);
    lv_label_set_text_fmt(release, "v%s", app->version);
    fit(release, lv_label_get_text(release), base_font_14, 90, selected);
    lv_obj_t * src = ui_text_at(line, origin, base_font_14, MUTED, LV_ALIGN_LEFT_MID, 221, 0);
    bool badge     = app->available || app->update_version || app->backup_available;
    fit(src, origin, base_font_14, badge ? 87 : 150, selected);
    if(badge) {
        lv_obj_t * pill     = ui_box(line, 313, 6, 61, 22, 7, 0x442635);
        const char * action = app->available ? "可安装" : !s->catalog.root ? "模拟" : "有更新";
        for(int i = 0; i < app->offer_count; i++) {
            const app_offer_t * o = &app->offers[i];
            if(app->backup_available && o->backup_only && !o->unsafe && !o->conflict && !o->current &&
               (o->update || !*o->backup_current)) {
                action = *o->backup_current ? "备份更新" : "可备份";
                break;
            }
        }
        ui_center(pill, action, base_font_14, CONNECTED, 0, 0);
    }
    ui_text_at(line, LV_SYMBOL_RIGHT, &lv_font_montserrat_12, selected ? WHITE : MUTED, LV_ALIGN_RIGHT_MID, -10, 0);
}

static void list_show(void)
{
    const settings_model_t * m = &setting_ui.model;
    const settings_apps_t * s  = &m->apps;
    const int count            = apps_list_count(s);
    lv_label_set_text(setting_ui.title, s->browsing_new ? "应用  /  未安装应用" : "应用  /  已安装应用");
    if(s->source_notice) {
        lv_obj_set_style_text_color(setting_ui.status, lv_color_hex(m->write_failed ? 0xff928f : WHITE), 0);
        lv_label_set_text(setting_ui.status, s->source_notice);
    } else if(!s->browsing_new && s->backups)
        lv_label_set_text_fmt(setting_ui.status, "%d 个应用 · %d 个可备份", count, s->backups);
    else if(!s->browsing_new && s->updates)
        lv_label_set_text_fmt(setting_ui.status, "%d 个应用 · %d 个可更新", count, s->updates);
    else
        lv_label_set_text_fmt(setting_ui.status, "%d 个应用", count);
    if(!count) {
        ui_footer(false, true);
        ui_icon(setting_ui.body, m->home, 63, BODY_H / 2, RADIO_ICON);
        lv_obj_t * panel   = ui_box(setting_ui.body, 122, 0, 402, BODY_H, 12, PANEL);
        const char * empty = !s->browsing_new                             ? "暂无已安装应用"
                             : s->catalog.root && !s->catalog.has_catalog ? "软件源目录不可用"
                                                                          : "暂无可安装版本";
        ui_center(panel, empty, base_font_18, WHITE, 0, s->browsing_new ? -14 : 0);
        if(s->browsing_new) ui_center(panel, "按 R 管理软件源并刷新清单", base_font_14, MUTED, 0, 17);
        return;
    }
    lv_label_set_text(setting_ui.hint_enter, s->browsing_new ? "选版本" : "详情");
    int visible      = LV_MIN(count, APPS_VISIBLE);
    lv_obj_t * panel = ui_box(setting_ui.body, 122, 0, 402, visible * 34, 11, PANEL);
    lv_obj_set_style_clip_corner(panel, true, 0);
    int row      = 0;
    bool divider = false;
    for(int i = 0; i < s->catalog.count && row < s->top + visible; i++) {
        if(!apps_matches(s, i)) continue;
        if(row >= s->top) {
            list_row(panel, i, 34 * (row - s->top), divider);
            divider = i != s->selected;
        }
        row++;
    }
    if(count > visible) {
        int height      = LV_MAX(8, BODY_H * visible / count);
        int y           = (BODY_H - height) * s->top / (count - visible);
        lv_obj_t * rail = ui_box(setting_ui.body, 529, 0, 3, BODY_H, 2, PANEL);
        ui_accent_gradient(ui_box(rail, 0, y, 3, height, 2, AZURE), LV_GRAD_DIR_VER);
    }
}

static const char * backup_state(bool current, bool older, const char * saved)
{
    if(current) return "已备份";
    if(older) return "降级备份";
    return *saved ? "更新备份" : "保存备份";
}

static void versions_show(const settings_apps_t * s, const app_record_t * app)
{
    lv_label_set_text(setting_ui.title, "应用  /  选择来源和版本");
    lv_obj_set_style_max_width(setting_ui.status, 272, 0);
    if(app->available) lv_label_set_text_fmt(version_label, "v%s", app->offers[s->version_index].version);
    const app_offer_t * selected = &app->offers[s->version_index];
    if(s->source_notice)
        lv_label_set_text(setting_ui.status, s->source_notice);
    else
        lv_label_set_text_fmt(setting_ui.status, "%s  ·  %d/%d", selected->source, s->version_index + 1,
                              app->offer_count);
    lv_label_set_text(setting_ui.hint_enter, "选择");
    int count        = LV_MIN(5, app->offer_count);
    int first        = LV_CLAMP(0, s->version_index - 2, app->offer_count - count);
    lv_obj_t * panel = ui_box(setting_ui.body, 122, 0, 402, 34 * count, 11, PANEL);
    lv_obj_set_style_clip_corner(panel, true, 0);
    for(int i = 0; i < count; i++) {
        int idx               = first + i;
        bool focus            = idx == s->version_index;
        const app_offer_t * o = &app->offers[idx];
        lv_obj_t * line       = ui_box(panel, 0, i * 34, 402, 34, 0, PANEL);
        if(focus) ui_radio_focus(line, 10);
        const char * label = apps_source_name(&s->catalog, o->source);
        fit(ui_text_at(line, label, base_font_16, WHITE, LV_ALIGN_LEFT_MID, 12, 0), label, base_font_16, 143, focus);
        lv_obj_t * version = ui_text_at(line, "", base_font_14, WHITE, LV_ALIGN_LEFT_MID, 166, 0);
        lv_label_set_text_fmt(version, "v%s", o->version);
        fit(version, lv_label_get_text(version), base_font_14, 103, focus);
        const char * state = o->unsafe        ? "需升级工具"
                             : o->conflict    ? "版本冲突"
                             : o->backup_only ? backup_state(o->current, o->older, o->backup_current)
                             : o->current     ? "当前版本"
                             : o->older       ? "降级"
                             : o->update      ? "更新"
                             : app->available ? "安装"
                             : !strcmp(o->version, app->version) && strstr(o->version, "-dev") ? "更换开发版"
                                                                                               : "换源";
        lv_obj_t * status  = ui_text_at(line, "", base_font_14,
                                       o->unsafe || o->conflict || o->older ? 0xff928f
                                        : o->current                         ? MUTED
                                                                             : CONNECTED,
                                        LV_ALIGN_RIGHT_MID, -12, 0);
        bool cached        = o->cached && !o->current && !o->unsafe && !o->conflict;
        lv_label_set_text_fmt(status, "%s%s", cached ? "缓存 · " : "", state);
        ui_clickable(line, ui_click_item, idx);
        lv_obj_add_flag(line, LV_OBJ_FLAG_PRESS_LOCK);
        lv_obj_add_event_cb(line, swipe, LV_EVENT_PRESSED, NULL);
        lv_obj_add_event_cb(line, swipe, LV_EVENT_RELEASED, NULL);
    }
}

static void sources_show(const settings_apps_t * s)
{
    lv_label_set_text(setting_ui.title, "应用  /  软件源");
    ui_icon(setting_ui.body, setting_ui.model.home, 63, BODY_H / 2, RADIO_ICON);
    lv_label_set_text(setting_ui.status, s->source_notice ? s->source_notice : "");
    int count = s->catalog.source_count;
    if(!s->source_notice && s->source_index > 0 && s->source_index <= count) {
        const developer_t * developer = s->catalog.sources[s->source_index - 1].developer;
        lv_obj_set_style_max_width(setting_ui.status, 250, 0);
        lv_label_set_text(setting_ui.status, developer_badge(developer));
        lv_obj_set_style_text_color(setting_ui.status, lv_color_hex(developer ? CONNECTED : 0xff928f), 0);
    }
    int add = count + 1;
    lv_label_set_text(setting_ui.hint_enter, s->source_index == add ? "添加"
                                             : s->source_index > 1  ? "管理"
                                             : s->source_index      ? "切换"
                                                                    : "刷新");
    int start        = LV_MIN(LV_MAX(0, count - 4), LV_MAX(0, s->source_index - 4));
    int visible      = LV_MIN(4, count);
    lv_obj_t * panel = ui_box(setting_ui.body, 122, 0, 402, visible * 33, 10, PANEL);
    lv_obj_set_style_clip_corner(panel, true, 0);
    for(int i = 0; i < visible; i++) {
        int idx                  = start + i;
        const app_source_t * src = &s->catalog.sources[idx];
        lv_obj_t * line          = ui_box(panel, 0, i * 33, 402, 33, 10, PANEL);
        bool focused             = s->source_index == idx + 1;
        if(focused) ui_radio_focus(line, 10);
        const char * title = src->label;
        lv_obj_t * label   = ui_text_at(line, title, base_font_16, WHITE, LV_ALIGN_LEFT_MID, 14, 0);
        fit(label, title, base_font_16, 243, focused);
        if(idx == 0)
            ui_text_at(line, "GitHub", base_font_14, MUTED, LV_ALIGN_RIGHT_MID, -75, 0);
        else {
            ui_text_at(line, "管理", base_font_14, MUTED, LV_ALIGN_RIGHT_MID, -88, 0);
            ui_text_at(line, LV_SYMBOL_RIGHT, &lv_font_montserrat_12, MUTED, LV_ALIGN_RIGHT_MID, -72, 0);
        }
        lv_obj_t * toggle = ui_box(line, 338, 0, 64, 33, 0, NO_FILL);
        ui_radio_switch(toggle, src->enabled, 19, 0, 0);
        ui_clickable(toggle, ui_click_item, SOURCE_TOGGLE_BASE + idx);
        ui_clickable(line, ui_click_item, idx + 1);
        lv_obj_add_flag(line, LV_OBJ_FLAG_PRESS_LOCK);
        lv_obj_add_event_cb(line, swipe, LV_EVENT_PRESSED, NULL);
        lv_obj_add_event_cb(line, swipe, LV_EVENT_RELEASED, NULL);
    }
    for(int i = 0; i < 2; i++) {
        int id         = i ? 0 : add;
        lv_obj_t * btn = ui_box(setting_ui.body, 122 + i * 204, 135, 198, 36, 10, PANEL);
        if(s->source_index == id) ui_radio_focus(btn, 10);
        ui_center(btn, i ? "刷新应用清单" : "添加自定义软件源", base_font_16, WHITE, 0, 0);
        ui_clickable(btn, ui_click_item, id);
    }
}

static void operation_show(const settings_apps_t * s)
{
    const char * title   = "应用  /  软件源";
    const char * message = "正在保存软件源设置";
    bool cancel          = apps_job_cancellable(s);
    switch(s->job) {
        case PKG_INVENTORY:
            title   = "应用  /  核对状态";
            message = s->check == CHECK_RESULT ? "正在核对写入结果" : "正在读取本机应用清单";
            break;
        case PKG_LIST:
            title   = "应用  /  详情";
            message = "正在检查可回滚版本";
            break;
        case PKG_INSTALL_PLAN:
        case PKG_LOCAL_PLAN:
        case PKG_PLAN:
            title   = "应用  /  操作预检";
            message = "正在核对版本、来源和运行库";
            break;
        case PKG_CLEAN:
            title   = "应用  /  下载缓存";
            message = "正在清理下载缓存";
            break;
        case PKG_CACHE_SCAN:
            title   = "应用  /  下载缓存";
            message = "正在统计下载缓存";
            break;
        case PKG_LOCAL_SCAN:
            title   = "应用  /  本地安装";
            message = "正在检查本地安装包";
            break;
        case PKG_LOCAL_INSTALL:
            title = "应用  /  本地安装";
            message = s->target.backup_only ? "正在校验并保存正式版备份" : "正在校验并安装，请勿关机";
            break;
        case PKG_GITHUB_CHECK: message = "正在检查 GitHub 发布信息"; break;
        case PKG_GITHUB_ADD: message = "正在验证并添加软件源"; break;
        case PKG_REFRESH: message = "正在刷新应用清单"; break;
        default: break;
    }
    lv_label_set_text(setting_ui.title, title);
    lv_label_set_text(setting_ui.status, "");
    ui_footer(false, true);
    if(cancel)
        lv_label_set_text(setting_ui.hint_back, "取消");
    else
        lv_obj_add_flag(lv_obj_get_parent(setting_ui.hint_back), LV_OBJ_FLAG_HIDDEN);
    ui_icon(setting_ui.body, setting_ui.model.home, 63, BODY_H / 2, RADIO_ICON);
    lv_obj_t * panel = ui_box(setting_ui.body, 122, 0, 402, BODY_H, 12, PANEL);
    lv_obj_align(ui_radio_spinner_create(panel, 22), LV_ALIGN_CENTER, 0, -21);
    ui_center(panel, s->cancelling ? "正在取消" : message, base_font_16, WHITE, 0, 18);
}

static void local_show(const settings_apps_t * s)
{
    lv_label_set_text(setting_ui.title, "应用  /  本地安装");
    lv_obj_remove_flag(source_button, LV_OBJ_FLAG_HIDDEN);

    lv_obj_set_style_max_width(setting_ui.status, 250, 0);
    lv_obj_align(setting_ui.status, LV_ALIGN_RIGHT_MID, -99, 0);
    int count = s->catalog.local_count;
    if(s->source_notice)
        lv_label_set_text(setting_ui.status, s->source_notice);
    else
        lv_label_set_text_fmt(setting_ui.status, "%d 个安装包", count);
    if(!count) {
        ui_footer(false, true);
        lv_obj_t * panel = ui_box(setting_ui.body, 12, 0, 512, BODY_H, 12, PANEL);
        ui_center(panel, "未找到本地安装包", base_font_18, WHITE, 0, -33);
        ui_center(panel, "请将 .pgsapp 文件复制到以下目录后重新扫描", base_font_14, MUTED, 0, 0);
        ui_center(panel, "/userdata/pgs/inbox/", base_font_16, CONNECTED, 0, 30);
        return;
    }
    int visible      = LV_MIN(5, count);
    int first        = LV_CLAMP(0, s->local_index - 2, count - visible);
    lv_obj_t * panel = ui_box(setting_ui.body, 12, 0, 512, visible * 34, 11, PANEL);
    lv_obj_set_style_clip_corner(panel, true, 0);
    for(int i = 0; i < visible; i++) {
        int idx                 = first + i;
        const local_app_t * app = &s->catalog.local[idx];
        lv_obj_t * line         = ui_box(panel, 0, i * 34, 512, 34, 0, PANEL);
        if(idx == s->local_index) ui_radio_focus(line, 10);
        const char * title = *app->name ? app->name : app->file;
        lv_obj_t * name    = ui_text_at(line, title, base_font_16, WHITE, LV_ALIGN_LEFT_MID, 14, 0);
        fit(name, title, base_font_16, 164, idx == s->local_index);
        if(*app->source) {
            const char * src = apps_source_name(&s->catalog, app->source);
            fit(ui_text_at(line, src, base_font_14, MUTED, LV_ALIGN_LEFT_MID, 281, 0), src, base_font_14, 120,
                idx == s->local_index);
        }
        if(*app->version) {
            lv_obj_t * ver = ui_text_at(line, "", base_font_14, MUTED, LV_ALIGN_LEFT_MID, 189, 0);
            lv_label_set_text_fmt(ver, "v%s", app->version);
            fit(ver, lv_label_get_text(ver), base_font_14, 85, idx == s->local_index);
        }
        const char * state = app->unsafe     ? "需升级工具"
                             : app->conflict ? "版本冲突"
                             : app->backup_only && (app->status == LOCAL_READY || app->status == LOCAL_OLD)
                                 ? backup_state(app->status == LOCAL_OLD, app->older, app->backup_current)
                             : app->status == LOCAL_READY       ? (app->older     ? "可降级"
                                                                   : app->upgrade ? "可更换"
                                                                                  : "可安装")
                             : app->status == LOCAL_OLD         ? "无需安装"
                             : app->status == LOCAL_MISSING_LIB ? "缺少共享库"
                                                                : "验证失败";
        uint32_t color     = app->unsafe || app->conflict || app->older ? 0xff928f
                             : app->status == LOCAL_READY               ? CONNECTED
                                                                        : MUTED;
        ui_text_at(line, state, base_font_14, color, LV_ALIGN_RIGHT_MID, -14, 0);
        ui_clickable(line, ui_click_item, idx);
        lv_obj_add_flag(line, LV_OBJ_FLAG_PRESS_LOCK);
        lv_obj_add_event_cb(line, swipe, LV_EVENT_PRESSED, NULL);
        lv_obj_add_event_cb(line, swipe, LV_EVENT_RELEASED, NULL);
    }
    lv_label_set_text(setting_ui.hint_enter, "查看");
}

static bool refresh(void)
{
    /* A readback spinner and the progress panel can both have APPS_RUNNING.
     * Never reuse step widgets or an identity label after a full rebuild. */
    return progress_rendered && apps_progress_update();
}

static void reset(void)
{
    progress_rendered = false;
    lv_obj_add_flag(source_button, LV_OBJ_FLAG_HIDDEN);

    lv_obj_set_style_max_width(setting_ui.status, 310, 0);
    lv_obj_remove_flag(lv_obj_get_parent(setting_ui.hint_back), LV_OBJ_FLAG_HIDDEN);
}

static void show(void)
{
    const settings_apps_t * s = &setting_ui.model.apps;
    const app_record_t * app  = apps_selected(s);
    if(s->job != PKG_IDLE && s->job != PKG_INSTALL && s->job != PKG_DOWNLOAD && s->job != PKG_APPLY) {
        operation_show(s);
        return;
    }
    if(s->screen == APPS_HOME || s->screen == APPS_CACHE || s->screen == APPS_CLEAN ||
       s->screen == APPS_SOURCE_DETAIL || s->screen == APPS_REMOVE) {
        apps_manage_show(s);
        return;
    }
    if(s->screen == APPS_LOCAL_CONFIRM ||
       (s->screen == APPS_CONFIRM && s->catalog.root && s->action != APP_CLEAR_DATA)) {
        apps_package_confirm(s, app);
        return;
    }
    if(s->screen == APPS_LOCAL) {
        local_show(s);
        return;
    }
    if(s->screen == APPS_GITHUB || s->screen == APPS_RENAME || s->screen == APPS_TRUST) {
        apps_import_show(s);
        return;
    }
    if(s->screen == APPS_SOURCES) {
        sources_show(s);
        return;
    }
    if(app) identity(app);
    if(s->screen == APPS_VERSIONS)
        versions_show(s, app);
    else if(s->screen == APPS_LIST)
        list_show();
    else if(s->screen == APPS_RUNNING || s->screen == APPS_DONE) {
        progress_rendered = true;
        apps_progress_show();
    } else
        apps_detail_show();
}

static bool input(settings_key_t key)
{
    const settings_apps_t * s = &setting_ui.model.apps;
    if(s->job != PKG_IDLE) return key != NAV_BACK || !apps_job_cancellable(s);
    if(s->screen == APPS_RUNNING) return key != NAV_BACK;
    if((s->screen == APPS_GITHUB || s->screen == APPS_RENAME) && key == NAV_ENTER && setting_ui.text_input) {
        const char * value = lv_textarea_get_text(setting_ui.text_input);
        char * dest =
            s->screen == APPS_RENAME ? setting_ui.model.apps.catalog.alias : setting_ui.model.apps.catalog.project;
        if(strlen(value) >= (s->screen == APPS_RENAME ? sizeof(s->catalog.alias) : sizeof(s->catalog.project)))
            return true;
        strcpy(dest, value);
    }
    return false;
}

static bool text_key(uint32_t key)
{
    settings_apps_t * s = &setting_ui.model.apps;
    if(s->job != PKG_IDLE) return false;
    if(s->screen == APPS_GITHUB || s->screen == APPS_RENAME) return ui_radio_text_key(key, false);
    if((key == 'l' || key == 'L') && (s->screen == APPS_HOME || s->screen == APPS_LIST) && s->catalog.root) {
        s->home_index = HOME_LOCAL;
        s->screen     = APPS_HOME;
        settings_input(&setting_ui.model, NAV_ENTER);
        setting_ui.dirty = true;
        return true;
    }
    return false;
}

const settings_view_t apps_view = {
    .create = create, .reset = reset, .input = input, .text_key = text_key, .show = show, .refresh = refresh};
