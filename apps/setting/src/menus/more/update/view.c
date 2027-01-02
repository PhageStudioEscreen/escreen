#include "ui/radio.h"
#include <stdio.h>
#include "menus/more/update/update.h"

static void line(lv_obj_t * parent, int y, const char * value, uint32_t color)
{
    lv_obj_t * label = ui_text_at(parent, value, base_font_16, color, LV_ALIGN_LEFT_MID, 16, y);
    lv_obj_set_style_max_width(label, 478, 0);
    lv_label_set_long_mode(label, LV_LABEL_LONG_SCROLL_CIRCULAR);
}
static void amount(char out[24], uint32_t bytes)
{
    if(bytes < 1024)
        snprintf(out, 24, "%u B", (unsigned)bytes);
    else if(bytes < (1 << 20))
        snprintf(out, 24, "%.1f KiB", bytes / 1024.0);
    else
        snprintf(out, 24, "%.1f MiB", bytes / 1048576.0);
}

static void show(void)
{
    const ota_data_t * s = &setting_ui.model.ota.data;
    lv_label_set_text(setting_ui.title, "更多设置  /  系统更新");
    lv_label_set_text(setting_ui.status, *s->current ? s->current : "EScreen");
    lv_obj_t * panel = ui_box(setting_ui.body, 12, 0, 512, BODY_H, 12, PANEL);
    char title[96], detail[128], total[24];
    amount(total, s->total);
    snprintf(title, sizeof(title), "当前系统  ·  %s", *s->current ? s->current : "未标记版本");
    if(setting_ui.model.ota.confirm) {
        bool cleanup = setting_ui.model.ota.cleanup;
        if(cleanup)
            snprintf(title, sizeof(title), "删除 %s 回退副本和更新缓存？约 %u MiB", s->previous,
                     (unsigned)s->reclaim_mib);
        else
            snprintf(title, sizeof(title), "备份并安装 %s？", s->version);
        line(panel, -55, title, WHITE);
        line(panel, -19,
             cleanup ? "保留应用和配置备份。需保留上版请先用 BoardDuet 导出。"
                     : "键盘将重启，更新期间请保持供电，不要拔线。",
             MUTED);
        for(int i = 0; i < 2; i++) {
            lv_obj_t * btn = ui_box(panel, 16 + i * 245, BODY_H - 56, 235, 42, 10, 0x30313c);
            if(setting_ui.model.ota.proceed == i) ui_radio_focus(btn, 10);
            ui_center(btn, i ? (cleanup ? "确认释放" : "备份并重启") : "取消", base_font_16, WHITE, 0, 0);
            ui_clickable(btn, ui_click_item, i);
        }
        lv_label_set_text(setting_ui.hint_enter, "确认");
        lv_label_set_text(setting_ui.hint_back, "取消");
        return;
    }
    const char * note   = "通过键盘联网检查，不会自动重启或安装。";
    const char * action = "检查更新";
    switch(s->phase) {
        case OTA_AVAILABLE:
        case OTA_VERIFIED:
            snprintf(title, sizeof(title), "%s  ·  %s  ·  %s", s->phase == OTA_AVAILABLE ? "可下载" : "下载校验通过",
                     s->version, total);
            note   = s->notes;
            action = s->phase == OTA_AVAILABLE ? "下载更新" : s->installable ? "安装更新" : "重新检查";
            if(s->missing_mib) {
                snprintf(detail, sizeof(detail), "可用 %u MiB，需要 %u MiB，还差 %u MiB", (unsigned)s->free_mib,
                         (unsigned)s->required_mib, (unsigned)s->missing_mib);
                note   = detail;
                action = "重新检查";
            }
            break;
        case OTA_CURRENT: note = "已核对官方目录，没有更高版本。"; break;
        case OTA_WITHDRAWN: note = "当前没有可供下载的固件。"; break;
        case OTA_ERROR:
            note   = s->error;
            action = "重新检查";
            break;
        case OTA_CHECKING:
            note = setting_ui.model.ota.installing ? "正在复核固件并备份，请保持供电…" : "正在核对更新信息…";
            if(setting_ui.model.ota.cleanup) note = "正在核对并释放升级空间…";
            if(s->retry_after) note = "网络暂时中断，稍后自动重试下载。";
            break;
        case OTA_REBOOTING: note = "已请求重启，请保持供电。"; break;
        case OTA_IDLE:
            if(s->cleaned) note = "已清理上版系统和下载缓存，请重新检查更新。";
            break;
        case OTA_VERIFYING:
        case OTA_DOWNLOADING: {
            snprintf(title, sizeof(title), "%s%s  ·  %s", s->phase == OTA_VERIFYING ? "正在校验" : "正在下载",
                     s->boot ? "启动镜像" : "系统镜像", s->version);
            char done[24], speed[24];
            amount(done, s->done);
            amount(speed, s->speed);
            if(s->speed && s->done < s->total)
                snprintf(detail, sizeof(detail), "%s / %s  ·  %s/s  ·  约 %u 秒", done, total, speed,
                         (unsigned)((s->total - s->done - 1) / s->speed + 1));
            else
                snprintf(detail, sizeof(detail), "%s / %s", done, total);
            note             = detail;
            lv_obj_t * track = ui_box(panel, 16, 97, 480, 6, 3, 0x414450);
            int pixels       = (uint64_t)s->done * 480 / s->total;
            if(pixels) ui_box(track, 0, 0, pixels, 6, 3, CONNECTED);
            break;
        }
    }
    line(panel, -55, title, WHITE);
    line(panel, -20, note, s->phase == OTA_ERROR || s->missing_mib ? 0xff9996 : MUTED);
    if(ota_busy(s)) {
        lv_label_set_text(setting_ui.hint_enter, "");
        if(setting_ui.model.ota.installing || s->phase == OTA_REBOOTING)
            ui_footer(false, true);
        else
            line(panel, 46, "可返回，稍后重新进入查看结果。", MUTED);
    } else {
        lv_label_set_text(setting_ui.hint_enter, "确认");
        if(*s->cleanup_token) {
            lv_obj_t * clear = ui_box(panel, 16, BODY_H - 56, 224, 42, 10, 0x30313c);
            if(setting_ui.model.ota.cleanup) ui_radio_focus(clear, 10);
            ui_center(clear, "释放升级空间", base_font_16, WHITE, 0, 0);
            ui_clickable(clear, ui_click_item, 1);
        } else if(s->missing_mib)
            ui_text_at(panel, "请先腾出用户存储空间", base_font_14, MUTED, LV_ALIGN_LEFT_MID, 16, 46);
        else if(s->phase == OTA_AVAILABLE || s->phase == OTA_VERIFIED)
            ui_text_at(panel, s->phase == OTA_AVAILABLE ? "仅下载，替换旧更新缓存" : "已保存，尚未安装", base_font_14,
                       MUTED, LV_ALIGN_LEFT_MID, 16, 46);
        lv_obj_t * btn = ui_box(panel, 318, BODY_H - 56, 176, 42, 10, 0x30313c);
        if(!setting_ui.model.ota.cleanup) ui_radio_focus(btn, 10);
        ui_center(btn, action, base_font_16, WHITE, 0, 0);
        ui_clickable(btn, ui_click_item, 0);
    }
}
const settings_view_t ota_view = {.show = show};
