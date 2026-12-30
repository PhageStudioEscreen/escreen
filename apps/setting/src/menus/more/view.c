#include "ui/controls.h"
#include "storage/storage.h"
#include "system/view.h"
#include "language/view.h"

static void capacity_label(lv_obj_t * label, const char * used, uint32_t total_mib)
{
    char total[16];
    storage_capacity_text(total, total_mib);
    lv_label_set_text_fmt(label, "已用 %s / %s", used, total);
}

static void value(lv_obj_t * line, int row)
{
    const settings_model_t * m = &setting_ui.model;
    settings_item_t item       = settings_item(m, row);
    if(item.kind == ITEM_TOGGLE) {
        ui_radio_switch(line, settings_number(m, item.key), 22, 165, 0);
        return;
    }
    char scratch[16];
    const char * text = settings_value(m, row, scratch);
    if(item.kind == ITEM_CHOICE && m->editing && m->tile == row) {
        ui_center(line, text, base_font_16, WHITE, 106, 0);
        for(int i = 0; i < 2; i++) {
            lv_obj_t * arrow = ui_box(line, 223 + 128 * i, 4, 40, 33, 8, 0x292a34);
            ui_center(arrow, i ? LV_SYMBOL_RIGHT : LV_SYMBOL_LEFT, &lv_font_montserrat_14, WHITE, 0, 0);
            ui_clickable(arrow, ui_click_key, i ? NAV_RIGHT : NAV_LEFT);
        }
        return;
    }
    bool arrow       = item.kind == ITEM_LINK || item.kind == ITEM_CHOICE || item.kind == ITEM_ACTION;
    lv_obj_t * label = ui_text_at(line, text, base_font_16, MUTED, LV_ALIGN_RIGHT_MID, arrow ? -36 : -14, 0);
    if(item.target == PAGE_STORAGE && storage_usage_percent(&m->data.partitions[PARTITION_USER]) >= 0)
        capacity_label(label, text, m->data.partitions[PARTITION_USER].total_mib);
    lv_obj_set_style_max_width(label, 240, 0);
    lv_label_set_long_mode(label, LV_LABEL_LONG_SCROLL_CIRCULAR);
    if(arrow) ui_text_at(line, LV_SYMBOL_RIGHT, &lv_font_montserrat_12, MUTED, LV_ALIGN_RIGHT_MID, -15, 0);
}

static void partition_row(lv_obj_t * line, int row)
{
    const settings_model_t * m            = &setting_ui.model;
    const storage_partition_t * partition = &m->data.partitions[row];
    int usage                             = storage_usage_percent(partition);
    ui_text_at(line, settings_item(m, row).label, base_font_16, WHITE, LV_ALIGN_LEFT_MID, 16, -14);
    if(usage < 0) {
        ui_text_at(line, "暂无数据", base_font_16, MUTED, LV_ALIGN_RIGHT_MID, -16, -14);
        return;
    }
    char used[16], percent[16];
    storage_capacity_text(used, partition->used_mib);
    lv_obj_t * capacity = ui_text_at(line, "", base_font_16, MUTED, LV_ALIGN_LEFT_MID, 108, -14);
    lv_obj_set_style_max_width(capacity, 176, 0);
    lv_label_set_long_mode(capacity, LV_LABEL_LONG_SCROLL_CIRCULAR);
    capacity_label(capacity, used, partition->total_mib);
    ui_text_at(line, "使用率", base_font_14, MUTED, LV_ALIGN_LEFT_MID, 292, -14);
    ui_text_at(line, settings_value(m, row, percent), base_font_18, WHITE, LV_ALIGN_RIGHT_MID, -16, -14);

    enum { WIDTH = 370 };
    lv_obj_t * track = ui_box(line, 16, 51, WIDTH, 10, 5, 0x34343e);
    if(usage) {
        lv_obj_t * fill = ui_box(track, 0, 0, (WIDTH * usage + 50) / 100, 10, 5, AZURE);
        ui_accent_gradient(fill, LV_GRAD_DIR_HOR);
    }
}

static void show(void)
{
    const settings_model_t * m = &setting_ui.model;
    if(m->page == PAGE_LANGUAGE && m->data.clock.mode) {
        clock_show();
        return;
    }
    const settings_page_def_t * page = settings_pages[m->page];
    if(m->page != PAGE_MORE) lv_label_set_text_fmt(setting_ui.title, "更多设置  /  %s", page->title);
    settings_item_t selected = settings_item(m, m->tile);
    if(m->write_failed)
        lv_label_set_text(setting_ui.status, "设置未保存，请重试");
    else if(m->editing)
        lv_label_set_text_fmt(setting_ui.status, "调整%s", selected.label);
    else
        lv_label_set_text(setting_ui.status, settings_text(m, KEY_DEVICE_LABEL));
    lv_label_set_text(setting_ui.hint_enter, m->editing                     ? "确定"
                                             : selected.kind == ITEM_INFO   ? "返回"
                                             : selected.kind == ITEM_TOGGLE ? "切换"
                                             : selected.kind == ITEM_CHOICE ? "调整"
                                                                            : "进入");
    lv_obj_t * side = ui_box(setting_ui.body, 12, 0, 102, BODY_H, 0, NO_FILL);
    ui_clickable(side, ui_click_key, NAV_BACK);
    ui_icon(side, m->home, 51, BODY_H / 2, RADIO_ICON);

    if(m->page == PAGE_MORE) {
        lv_obj_t * panel = ui_box(setting_ui.body, 122, 0, 402, BODY_H, 11, PANEL);
        lv_obj_set_style_clip_corner(panel, true, 0);
        for(int i = 0; i < page->list_rows; i++) {
            int id          = page->order[i];
            int y           = BODY_H * i / page->list_rows;
            lv_obj_t * line = ui_box(panel, 0, y, 402, BODY_H * (i + 1) / page->list_rows - y, 0, PANEL);
            if(id == m->tile)
                ui_radio_focus(line, 10);
            else if(i && page->order[i - 1] != m->tile)
                ui_box(line, 13, 0, 376, 1, 0, 0x303136);
            ui_clickable(line, ui_click_item, id);
            ui_text_at(line, settings_item(m, id).label, base_font_16, WHITE, LV_ALIGN_LEFT_MID, 14, 0);
            value(line, id);
        }
    } else if(page->list_rows == TILE_COUNT) {
        ui_pairs_t rows;
        ui_pairs_create(&rows, -1);
        ui_pairs_focus(&rows, m->tile);
        for(int i = 0; i < TILE_COUNT; i++) value(rows.line[i], i);
    } else {
        int gap    = page->list_rows == 2 ? 7 : 6;
        int height = (BODY_H + gap) / page->list_rows - gap;
        for(int i = 0; i < page->list_rows; i++) {
            lv_obj_t * line = ui_box(setting_ui.body, 122, i * (height + gap), 402, height, 10, PANEL);
            if(i == m->tile) ui_radio_focus(line, 10);
            if(m->page == PAGE_SYSTEM && i == SYSTEM_RESET && m->backend->stage && !m->data.preferences.can_reset)
                lv_obj_set_style_opa(line, LV_OPA_50, 0);
            else
                ui_clickable(line, ui_click_item, i);
            if(m->page == PAGE_STORAGE) {
                partition_row(line, i);
            } else {
                ui_text_at(line, settings_item(m, i).label, base_font_16, WHITE, LV_ALIGN_LEFT_MID, 14, 0);
                value(line, i);
            }
        }
    }
    if(m->page == PAGE_SYSTEM) system_management_show(m);
}

const settings_view_t more_view = {.show = show, .refresh = clock_refresh};
