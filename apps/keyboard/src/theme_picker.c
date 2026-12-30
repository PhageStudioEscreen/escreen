#include "theme_picker.h"
#include "theme_preview.h"
#include "theme_navigation.h"
#include "theme_restart.h"
#include "pgs_app_keyboard.h"
#include "pgs_transition.h"
#include <stdlib.h>
#include <string.h>

/* The picker owns a fixed number of LVGL objects, regardless of how many
 * theme directories exist. Keyboard and pointer actions use the same state. */
enum { CARD_COUNT = 3, STEP = 256, PITCH = 251, SLIDE_MS = 240 };
enum { OPEN_MS = 260, CLOSE_MS = 220, RECENTER_MS = 140 };
enum { SCREEN_W = PREVIEW_WIDTH * 2, SCREEN_H = PREVIEW_HEIGHT * 2, DOCKED = STEP * 7 / 8 };
enum { CARD_X = 130, CARD_Y = 42, CARD_W = PREVIEW_WIDTH + 8, CARD_H = PREVIEW_HEIGHT + 8 };
/* Match Settings' chrome and radio-list focus without linking another app. */
enum {
    BG      = 0x000000,
    PANEL   = 0x16161B,
    TEXT    = 0xF5F6FA,
    MUTED   = 0xA9ADBA,
    AZURE   = 0x6F9FE8,
    ROSE    = 0xC07098,
    CURRENT = 0xF3B1C6,
    KEYCAP  = 0x202128
};
typedef enum { CLOSED, BROWSE, ASK, SCANNING, MESSAGE, APPLYING, CLOSING } page_t;
typedef struct
{
    lv_obj_t * box;
    lv_obj_t * label;
    lv_obj_t * ring;
} button_t;

typedef struct
{
    lv_obj_t *holder, *image, *placeholder;
    unsigned index;
    bool bound;
    int side;
    lv_image_dsc_t picture;
    uint8_t pixels[PREVIEW_WIDTH * PREVIEW_HEIGHT * 4];
} card_t;

static struct
{
    page_t page;
    theme_catalog_t catalog;
    char current[PGS_PATH_MAX], seen[20];
    const char * warning;
    bool fallback, confirm, rebuild, cancel;
    theme_focus_t focus;
    unsigned selected, active, cursor, done, failed, total;
    int32_t position, dock;
    uint32_t saved_at;
    theme_job_t job;
    lv_obj_t *theme, *backdrop, *guard, *frame, *image;
    lv_draw_buf_t * snapshot;
    lv_obj_t *root, *counter, *shade, *title, *detail, *progress, *fill;
    button_t desktop, scan, left, right;
    lv_obj_t *ring, *name, *badge, *hint, *nav;
    lv_obj_t *prev_arrow, *next_arrow, *prev_key, *next_key;
    card_t cards[CARD_COUNT];
} picker;

static void clicked(lv_event_t * event);
static void carousel_input(lv_event_t * event);

static void show(lv_obj_t * obj, bool visible)
{
    if(visible)
        lv_obj_remove_flag(obj, LV_OBJ_FLAG_HIDDEN);
    else
        lv_obj_add_flag(obj, LV_OBJ_FLAG_HIDDEN);
}

static lv_obj_t * box(lv_obj_t * parent, int x, int y, int w, int h, uint32_t color, unsigned radius)
{
    lv_obj_t * obj = lv_obj_create(parent);
    lv_obj_remove_style_all(obj);
    lv_obj_remove_flag(obj, LV_OBJ_FLAG_SCROLLABLE | LV_OBJ_FLAG_CLICKABLE | LV_OBJ_FLAG_CLICK_FOCUSABLE);
    lv_obj_set_pos(obj, x, y);
    lv_obj_set_size(obj, w, h);
    lv_obj_set_style_radius(obj, radius, 0);
    lv_obj_set_style_bg_color(obj, lv_color_hex(color), 0);
    lv_obj_set_style_bg_opa(obj, LV_OPA_COVER, 0);
    return obj;
}

static lv_obj_t * label(lv_obj_t * parent, const char * text, const lv_font_t * font, uint32_t color)
{
    lv_obj_t * obj = lv_label_create(parent);
    lv_obj_set_style_text_font(obj, font, 0);
    lv_obj_set_style_text_color(obj, lv_color_hex(color), 0);
    lv_label_set_text(obj, text);
    lv_obj_center(obj);
    return obj;
}

static void gradient(lv_obj_t * obj, uint32_t from, uint32_t to, lv_grad_dir_t direction)
{
    lv_obj_set_style_bg_color(obj, lv_color_hex(from), 0);
    lv_obj_set_style_bg_grad_color(obj, lv_color_hex(to), 0);
    lv_obj_set_style_bg_grad_dir(obj, direction, 0);
}

static button_t button(lv_obj_t * parent, int x, int y, int w, int h, const char * text)
{
    button_t b;
    b.box  = box(parent, x, y, w, h, PANEL, 10);
    b.ring = box(b.box, 0, 0, lv_pct(100), lv_pct(100), AZURE, 10);
    gradient(b.ring, AZURE, ROSE, LV_GRAD_DIR_HOR);
    lv_obj_set_style_pad_all(b.ring, 1, 0);
    lv_obj_t * fill = box(b.ring, 0, 0, lv_pct(100), lv_pct(100), PANEL, 9);
    gradient(fill, 0x202534, 0x2A1E29, LV_GRAD_DIR_HOR);
    show(b.ring, false);
    b.label = label(b.box, text, base_font_16, TEXT);
    lv_obj_add_flag(b.box, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_add_event_cb(b.box, clicked, LV_EVENT_CLICKED, NULL);
    lv_obj_set_style_bg_color(b.box, lv_color_hex(0x303136), LV_STATE_PRESSED);
    return b;
}

static void emphasize(button_t b, bool active)
{
    show(b.ring, active);
    lv_obj_set_style_text_color(b.label, lv_color_hex(active ? TEXT : 0xC4C6D0), 0);
}

static void key_click(lv_event_t * event)
{
    theme_picker_key((uint32_t)(uintptr_t)lv_event_get_user_data(event));
}

static lv_obj_t * keycap(int x, int width, uint32_t key, const char * text, const lv_font_t * font)
{
    lv_obj_t * cap = box(picker.root, x, 212, width, 22, KEYCAP, 5);
    label(cap, text, font, 0xE2E5EE);
    lv_obj_add_flag(cap, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_set_ext_click_area(cap, 3);
    lv_obj_add_event_cb(cap, key_click, LV_EVENT_CLICKED, (void *)(uintptr_t)key);
    return cap;
}

static lv_obj_t * arrow(lv_obj_t * root, int x, const char * symbol)
{
    lv_obj_t * obj = box(root, x, CARD_Y + CARD_H / 2 - 14, 28, 28, BG, LV_RADIUS_CIRCLE);
    lv_obj_set_style_bg_opa(obj, LV_OPA_70, 0);
    label(obj, symbol, &lv_font_montserrat_14, TEXT);
    return obj;
}

static void create_carousel(lv_obj_t * root)
{
    picker.ring = box(root, CARD_X, CARD_Y, CARD_W, CARD_H, AZURE, 14);
    gradient(picker.ring, AZURE, ROSE, LV_GRAD_DIR_HOR);
    lv_obj_set_style_pad_all(picker.ring, 2, 0);
    box(picker.ring, 0, 0, lv_pct(100), lv_pct(100), BG, 12);
    for(unsigned i = 0; i < CARD_COUNT; ++i) {
        card_t * card = &picker.cards[i];
        card->holder  = box(root, 0, 0, PREVIEW_WIDTH, PREVIEW_HEIGHT, PANEL, 10);
        lv_obj_set_style_clip_corner(card->holder, true, 0);
        card->image = lv_image_create(card->holder);
        lv_image_set_pivot(card->image, 0, 0);
        card->placeholder = label(card->holder, "暂无预览", base_font_16, MUTED);
        lv_label_set_long_mode(card->placeholder, LV_LABEL_LONG_DOT);
        lv_obj_set_style_text_align(card->placeholder, LV_TEXT_ALIGN_CENTER, 0);
        card->picture = (lv_image_dsc_t){.header    = {.magic  = LV_IMAGE_HEADER_MAGIC,
                                                       .cf     = LV_COLOR_FORMAT_ARGB8888,
                                                       .w      = PREVIEW_WIDTH,
                                                       .h      = PREVIEW_HEIGHT,
                                                       .stride = PREVIEW_WIDTH * 4},
                                         .data_size = sizeof(card->pixels),
                                         .data      = card->pixels};
    }
    picker.prev_arrow = arrow(root, CARD_X - 47, LV_SYMBOL_LEFT);
    picker.next_arrow = arrow(root, CARD_X + CARD_W + 19, LV_SYMBOL_RIGHT);
    picker.name       = label(root, "", base_font_18, TEXT);
    lv_label_set_long_mode(picker.name, LV_LABEL_LONG_SCROLL_CIRCULAR);
    picker.badge = label(root, "当前", base_font_14, CURRENT);

    /* One hit surface across the gaps. Dragging can never apply a theme. */
    lv_obj_t * surface = box(root, 0, CARD_Y, 536, 163, BG, 0);
    lv_obj_set_style_bg_opa(surface, LV_OPA_TRANSP, 0);
    lv_obj_add_flag(surface, LV_OBJ_FLAG_CLICKABLE | LV_OBJ_FLAG_PRESS_LOCK);
    lv_obj_add_event_cb(surface, carousel_input, LV_EVENT_PRESSED, NULL);
    lv_obj_add_event_cb(surface, carousel_input, LV_EVENT_PRESSING, NULL);
    lv_obj_add_event_cb(surface, carousel_input, LV_EVENT_CLICKED, NULL);
}

static void create_picker(void)
{
    picker.backdrop = box(lv_layer_top(), 0, 0, SCREEN_W, SCREEN_H, BG, 0);
    lv_obj_t * root = picker.root = box(picker.backdrop, 0, 0, SCREEN_W, SCREEN_H, BG, 0);
    lv_obj_add_flag(root, LV_OBJ_FLAG_CLICKABLE);

    gradient(box(root, 14, 9, 3, 17, AZURE, 0), AZURE, ROSE, LV_GRAD_DIR_VER);
    lv_obj_align(label(root, "键盘主题", base_font_18, TEXT), LV_ALIGN_TOP_LEFT, 25, 5);
    picker.counter = label(root, "", base_font_14, MUTED);
    lv_obj_align(picker.counter, LV_ALIGN_TOP_LEFT, 113, 8);
    picker.scan    = button(root, 323, 2, 130, 34, "");
    picker.desktop = button(root, 460, 2, 62, 34, "桌面");
    create_carousel(root);

    picker.prev_key = keycap(14, 29, LV_KEY_LEFT, LV_SYMBOL_LEFT, &lv_font_montserrat_12);
    picker.next_key = keycap(49, 29, LV_KEY_RIGHT, LV_SYMBOL_RIGHT, &lv_font_montserrat_12);
    picker.nav      = label(root, "", base_font_14, MUTED);
    lv_obj_align(picker.nav, LV_ALIGN_TOP_LEFT, 84, 213);
    keycap(135, 29, LV_KEY_UP, LV_SYMBOL_UP, &lv_font_montserrat_12);
    keycap(170, 29, LV_KEY_DOWN, LV_SYMBOL_DOWN, &lv_font_montserrat_12);
    lv_obj_align(label(root, "区域", base_font_14, MUTED), LV_ALIGN_TOP_LEFT, 205, 213);
    keycap(260, 49, LV_KEY_ENTER, "Enter", base_font_14);
    picker.hint = label(root, "", base_font_14, MUTED);
    lv_obj_align(picker.hint, LV_ALIGN_TOP_LEFT, 315, 213);
    keycap(451, 37, LV_KEY_ESC, "Esc", base_font_14);
    lv_obj_align(label(root, "返回", base_font_14, MUTED), LV_ALIGN_TOP_LEFT, 494, 213);

    picker.shade = box(root, 0, 0, 536, 240, BG, 0);
    lv_obj_set_style_bg_opa(picker.shade, LV_OPA_80, 0);
    lv_obj_add_flag(picker.shade, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_t * dialog = box(picker.shade, 60, 24, 416, 192, PANEL, 16);
    lv_obj_set_style_border_width(dialog, 1, 0);
    lv_obj_set_style_border_color(dialog, lv_color_hex(0x383842), 0);
    picker.title = label(dialog, "", base_font_20, TEXT);
    lv_obj_align(picker.title, LV_ALIGN_TOP_MID, 0, 19);
    picker.detail = label(dialog, "", base_font_16, MUTED);
    lv_obj_set_width(picker.detail, 374);
    lv_obj_set_style_text_align(picker.detail, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_align(picker.detail, LV_ALIGN_TOP_MID, 0, 63);
    picker.progress = box(dialog, 28, 105, 358, 6, 0x383842, 3);
    picker.fill     = box(picker.progress, 0, 0, 1, 6, AZURE, 3);
    gradient(picker.fill, AZURE, ROSE, LV_GRAD_DIR_HOR);
    picker.left  = button(dialog, 26, 130, 174, 42, "稍后");
    picker.right = button(dialog, 214, 130, 174, 42, "开始扫描");
    lv_obj_set_style_bg_color(picker.left.box, lv_color_hex(KEYCAP), 0);
    lv_obj_set_style_bg_color(picker.right.box, lv_color_hex(KEYCAP), 0);

    /* The touch shield stays full-screen even when the picture shrinks. */
    picker.guard = box(picker.backdrop, 0, 0, SCREEN_W, SCREEN_H, BG, 0);
    lv_obj_set_style_bg_opa(picker.guard, LV_OPA_TRANSP, 0);
    lv_obj_add_flag(picker.guard, LV_OBJ_FLAG_CLICKABLE | LV_OBJ_FLAG_PRESS_LOCK);
    picker.frame = box(picker.guard, 0, 0, SCREEN_W, SCREEN_H, BG, 0);
    lv_obj_set_style_bg_opa(picker.frame, LV_OPA_TRANSP, 0);
    lv_obj_set_style_clip_corner(picker.frame, true, 0);
}

static void update_scan_label(void)
{
    if(picker.catalog.missing)
        lv_label_set_text_fmt(picker.scan.label, "扫描预览 · %u", picker.catalog.missing);
    else
        lv_label_set_text(picker.scan.label, picker.catalog.count ? "重新生成预览" : "重新查找");
}

static bool has_neighbor(bool next)
{
    return picker.selected != theme_neighbor(picker.selected, picker.catalog.count, next);
}

static int32_t target_position(void)
{
    return (int32_t)picker.selected * STEP;
}

/* Consecutive indices always map to distinct slots. Rebind a slot only
 * after the outgoing card has moved entirely off screen. */
static void bind_card(card_t * card, unsigned index, int side)
{
    theme_entry_t * entry = picker.catalog.count ? &picker.catalog.items[index] : NULL;
    bool changed          = !card->bound || card->index != index;
    if(changed) {
        card->index = index;
        card->bound = true;
        if(entry && entry->cached) {
            lv_image_cache_drop(&card->picture);
            if(theme_preview_read(entry, card->pixels))
                lv_image_set_src(card->image, &card->picture);
            else {
                entry->cached = false;
                picker.catalog.missing++;
                update_scan_label();
            }
        }
        show(card->image, entry && entry->cached);
        show(card->placeholder, !entry || !entry->cached);
    }
    bool center = side == 0;
    if((!entry || !entry->cached) && (changed || card->side != side)) {
        lv_obj_set_width(card->placeholder, center ? 210 : 72);
        lv_label_set_text(card->placeholder, !entry ? "未找到主题" : center ? "暂无预览" : entry->name);
        lv_obj_align(card->placeholder,
                     center     ? LV_ALIGN_CENTER
                     : side < 0 ? LV_ALIGN_RIGHT_MID
                                : LV_ALIGN_LEFT_MID,
                     center ? 0 : side * 40, 0);
    }
    card->side = side;
}

static void layout_cards(void * unused, int32_t position)
{
    (void)unused;
    picker.position          = position;
    int anchor               = (position + STEP / 2) / STEP;
    bool visible[CARD_COUNT] = {false};
    for(int side = -1; side <= 1; ++side) {
        int index = anchor + side;
        if(index < 0 || (unsigned)index >= LV_MAX(1u, picker.catalog.count)) continue;
        unsigned slot = index % CARD_COUNT;
        visible[slot] = true;
        card_t * card = &picker.cards[slot];
        bind_card(card, index, side);
        int dx       = index * STEP - position;
        int distance = LV_MIN(abs(dx), STEP);
        int scale    = LV_SCALE_NONE - distance * LV_SCALE_NONE / (4 * STEP);
        int w        = PREVIEW_WIDTH * scale / LV_SCALE_NONE;
        int h        = PREVIEW_HEIGHT * scale / LV_SCALE_NONE;
        int x        = CARD_X + (CARD_W - w) / 2 + dx * PITCH / STEP;
        int y        = CARD_Y + (CARD_H - h) / 2;
        lv_obj_set_pos(card->holder, x, y);
        lv_obj_set_size(card->holder, w, h);
        lv_image_set_scale(card->image, scale);
        lv_obj_set_style_image_opa(card->image, LV_OPA_COVER - (LV_OPA_COVER - LV_OPA_50) * distance / STEP, 0);
        if(side == 0) {
            /* Fade the focus frame out between cards, then back in on arrival. */
            lv_obj_set_pos(picker.ring, x - 4, y - 4);
            lv_obj_set_size(picker.ring, w + 8, h + 8);
            lv_obj_set_style_opa(picker.ring, LV_OPA_COVER * (STEP - 2 * distance) / STEP, 0);
        }
    }
    for(unsigned i = 0; i < CARD_COUNT; ++i) show(picker.cards[i].holder, visible[i]);
    show(picker.prev_arrow, position == target_position() && has_neighbor(false));
    show(picker.next_arrow, position == target_position() && has_neighbor(true));
}

static void settle_cards(void)
{
    lv_anim_delete(&picker, layout_cards);
    if(picker.position != target_position()) layout_cards(NULL, target_position());
}

static void slide_cards(uint32_t duration)
{
    /* Retarget from the displayed position, even on a quick reversal. */
    lv_anim_delete(&picker, layout_cards);
    if(picker.position == target_position()) {
        layout_cards(NULL, target_position());
        return;
    }
    lv_anim_t slide;
    lv_anim_init(&slide);
    lv_anim_set_var(&slide, &picker);
    lv_anim_set_exec_cb(&slide, layout_cards);
    lv_anim_set_values(&slide, picker.position, target_position());
    lv_anim_set_duration(&slide, duration);
    lv_anim_set_path_cb(&slide, lv_anim_path_ease_out);
    if(!lv_anim_start(&slide)) layout_cards(NULL, target_position());
}

static void caption(void)
{
    unsigned n                  = picker.catalog.count;
    const theme_entry_t * entry = n ? &picker.catalog.items[picker.selected] : NULL;
    bool current                = entry && !strcmp(entry->path, picker.current);
    const char * name           = entry ? entry->name : "请添加主题后重新查找";
    int width                   = LV_MIN(336, lv_text_get_width(name, strlen(name), base_font_18, 0));
    lv_obj_set_width(picker.name, width);
    lv_label_set_text(picker.name, name);
    lv_obj_align(picker.name, LV_ALIGN_TOP_MID, current ? -20 : 0, 177);
    show(picker.badge, current);
    lv_obj_align(picker.badge, LV_ALIGN_TOP_MID, width / 2 + 6, 180);
}

static void reload_previews(void)
{
    /* Catalog indices and cache contents may have changed after a scan. */
    for(unsigned i = 0; i < CARD_COUNT; i++) picker.cards[i].bound = false;
    layout_cards(NULL, target_position());
    caption();
}

static void browse(void)
{
    picker.page = BROWSE;
    show(picker.shade, false);
    unsigned n                          = picker.catalog.count;
    static const char * const sources[] = {"内置", "导入", "外部"};
    if(n)
        lv_label_set_text_fmt(picker.counter, "%u / %u  ·  %s", picker.selected + 1, n,
                              sources[picker.catalog.items[picker.selected].source]);
    else
        lv_label_set_text(picker.counter, "0 / 0");
    bool focused = picker.focus == THEME_CAROUSEL;
    show(picker.ring, focused && n);
    emphasize(picker.scan, picker.focus == THEME_SCAN);
    emphasize(picker.desktop, picker.focus == THEME_DESKTOP);
    update_scan_label();
    bool left  = focused ? has_neighbor(false) : picker.focus == THEME_DESKTOP;
    bool right = focused ? has_neighbor(true) : picker.focus == THEME_SCAN;
    lv_obj_set_style_opa(picker.prev_key, left ? LV_OPA_COVER : LV_OPA_40, 0);
    lv_obj_set_style_opa(picker.next_key, right ? LV_OPA_COVER : LV_OPA_40, 0);
    bool same           = n && !strcmp(picker.current, picker.catalog.items[picker.selected].path);
    const char * action = same && !picker.fallback ? "返回主题" : "切换主题";
    lv_label_set_text(picker.nav, focused ? "主题" : "操作");
    lv_label_set_text(picker.hint, picker.focus == THEME_DESKTOP ? "回到桌面"
                                   : picker.focus == THEME_SCAN  ? (n ? "扫描预览" : "重新查找")
                                                                 : action);
}

static void dialog(page_t page, const char * title, const char * detail)
{
    settle_cards();
    picker.page    = page;
    picker.confirm = false;
    show(picker.shade, true);
    /* The modal owns the only focus ring until it is dismissed. */
    show(picker.ring, false);
    show(picker.scan.ring, false);
    show(picker.desktop.ring, false);
    lv_label_set_text(picker.title, title);
    lv_label_set_long_mode(picker.detail, page == SCANNING ? LV_LABEL_LONG_SCROLL_CIRCULAR : LV_LABEL_LONG_WRAP);
    lv_label_set_text(picker.detail, detail);
    lv_obj_set_y(picker.title, page == APPLYING ? 53 : 19);
    lv_obj_set_y(picker.detail, page == APPLYING ? 101 : 63);
    show(picker.progress, page == SCANNING);
    show(picker.left.box, page == ASK);
    show(picker.right.box, page != APPLYING);
    lv_obj_set_x(picker.right.box, page == ASK ? 214 : 120);
    lv_label_set_text(picker.right.label, page == ASK ? "开始扫描" : page == SCANNING ? "取消扫描" : "知道了");
    emphasize(picker.left, true);
    emphasize(picker.right, page == MESSAGE || page == SCANNING);
}

static void ask(void)
{
    picker.rebuild = !picker.catalog.missing;
    picker.total   = picker.rebuild ? picker.catalog.count : picker.catalog.missing;
    if(!picker.total) {
        dialog(MESSAGE, "未找到可用主题", "请检查主题目录和配置文件后重试。");
        return;
    }
    char message[160];
    snprintf(message, sizeof(message), "将逐个生成 %u 张静态预览，不切换主题。\n键帽和电量为示例，不读取真实按键。",
             picker.total);
    dialog(ASK, picker.rebuild ? "重新生成预览？" : "发现新主题，生成预览？", message);
}

static void refresh_catalog(void)
{
    lv_anim_delete(&picker, layout_cards);
    char target[PGS_PATH_MAX];
    strcpy(target, picker.catalog.count ? picker.catalog.items[picker.selected].path : picker.current);
    theme_catalog_read(&picker.catalog);
    picker.selected = 0;
    picker.active   = picker.catalog.count;
    for(unsigned i = 0; i < picker.catalog.count; ++i) {
        if(!strcmp(picker.catalog.items[i].path, target)) picker.selected = i;
        if(!strcmp(picker.catalog.items[i].path, picker.current)) picker.active = i;
    }
    picker.focus = picker.catalog.count && picker.page == CLOSED ? THEME_CAROUSEL : THEME_SCAN;
    reload_previews();
    browse();
}

bool theme_picker_transitioning(void)
{
    return picker.page == CLOSING || (picker.page != CLOSED && picker.dock < STEP);
}

/* FFmpeg's BGR0 padding is not alpha. Render just the live theme once into
 * an opaque buffer, never the picker, and never into the preview cache. */
static void capture_theme(void)
{
    if(picker.image || !picker.theme || picker.active >= picker.catalog.count) return;
    lv_draw_buf_t * snapshot = lv_snapshot_take(picker.theme, LV_COLOR_FORMAT_XRGB8888);
    if(!snapshot) return;
    if(snapshot->header.w != SCREEN_W || snapshot->header.h != SCREEN_H) {
        lv_draw_buf_destroy(snapshot);
        return;
    }
    picker.image = lv_image_create(picker.frame);
    if(!picker.image) {
        lv_draw_buf_destroy(snapshot);
        return;
    }
    picker.snapshot = snapshot;
    lv_image_set_pivot(picker.image, 0, 0);
    lv_image_set_src(picker.image, snapshot);
}

static void dock_theme(void * root, int32_t progress)
{
    picker.dock = progress;
    lv_obj_set_style_opa(root, LV_MIN(LV_OPA_COVER, LV_OPA_COVER * progress / (STEP * 3 / 4)), 0);
    if(!picker.image) return;

    /* Land at exactly half size before fading into the static preview.
     * On the way back the live theme takes its place before growing. */
    int travel = LV_MIN(progress, DOCKED);
    int scale  = LV_SCALE_NONE - LV_SCALE_NONE * travel / (2 * DOCKED);
    int width  = SCREEN_W * scale / LV_SCALE_NONE;
    int height = SCREEN_H * scale / LV_SCALE_NONE;
    lv_obj_set_pos(picker.frame, (SCREEN_W - width) / 2, (CARD_Y + 4) * travel / DOCKED);
    lv_obj_set_size(picker.frame, width, height);
    lv_obj_set_style_radius(picker.frame, 10 * travel / DOCKED, 0);
    lv_image_set_scale(picker.image, scale);
    int opacity = LV_MIN(LV_OPA_COVER, LV_OPA_COVER * (STEP - progress) / (STEP - DOCKED));
    lv_obj_set_style_image_opa(picker.image, opacity, 0);
    /* Don't show half a scan prompt behind the shrinking picture. */
    if(!lv_obj_has_flag(picker.shade, LV_OBJ_FLAG_HIDDEN))
        lv_obj_set_style_opa(picker.shade, LV_OPA_COVER - opacity, 0);
}

static void transition_finished(lv_anim_t * anim)
{
    (void)anim;
    show(picker.guard, false);
    if(picker.image) {
        lv_obj_set_style_opa(picker.shade, LV_OPA_COVER, 0);
        lv_obj_delete(picker.image);
        picker.image = NULL;
        lv_image_cache_drop(picker.snapshot);
        lv_draw_buf_destroy(picker.snapshot);
        picker.snapshot = NULL;
    }
    if(picker.page != CLOSING) return;
    lv_anim_delete(&picker, layout_cards);
    show(picker.backdrop, false);
    picker.page = CLOSED;
    free(picker.catalog.items);
    picker.catalog = (theme_catalog_t){0};
}

/* Reverse in place. With no active card or snapshot, just fade the menu. */
static void transition(uint32_t delay)
{
    lv_anim_delete(picker.root, dock_theme);
    bool opening = picker.page != CLOSING;
    int target   = opening ? STEP : 0;
    int distance = abs(target - picker.dock);
    if(distance) {
        capture_theme();
        lv_obj_set_style_bg_opa(picker.backdrop, picker.image ? LV_OPA_COVER : LV_OPA_TRANSP, 0);
        show(picker.guard, true);
        lv_anim_t anim;
        lv_anim_init(&anim);
        lv_anim_set_var(&anim, picker.root);
        lv_anim_set_exec_cb(&anim, dock_theme);
        lv_anim_set_values(&anim, picker.dock, target);
        lv_anim_set_delay(&anim, delay);
        lv_anim_set_duration(&anim, LV_MAX(1, (opening ? OPEN_MS : CLOSE_MS) * distance / STEP));
        lv_anim_set_path_cb(&anim, lv_anim_path_ease_in_out);
        lv_anim_set_completed_cb(&anim, transition_finished);
        if(lv_anim_start(&anim)) return;
    }
    dock_theme(picker.root, target);
    transition_finished(NULL);
}

void theme_picker_open(void)
{
    if(picker.page != CLOSED) return;
    if(!picker.root) create_picker();
    refresh_catalog();
    if(picker.warning) {
        dialog(MESSAGE, "主题加载失败", picker.warning);
        picker.warning = NULL;
    } else if(picker.catalog.missing && strcmp(picker.seen, picker.catalog.revision))
        ask();
    show(picker.backdrop, true);
    transition(0);
}

static void close_picker(void)
{
    /* Cancelling a different candidate must not expand the wrong picture. */
    uint32_t delay = 0;
    if(picker.active < picker.catalog.count) {
        if(picker.selected != picker.active) {
            picker.selected = picker.active;
            caption();
            browse();
        }
        if(picker.position != target_position() && picker.dock == STEP) {
            delay = RECENTER_MS;
            slide_cards(delay);
        } else
            settle_cards();
    }
    picker.page = CLOSING;
    transition(delay);
}

static void apply(void)
{
    if(!picker.catalog.count) {
        close_picker();
        return;
    }
    theme_entry_t * entry = &picker.catalog.items[picker.selected];
    if(!picker.fallback && !strcmp(picker.current, entry->path)) {
        close_picker();
        return;
    }
    struct keyboard_params * params = keyboard_theme_load(entry->path);
    if(!params) {
        dialog(MESSAGE, "主题不可用", "配置或素材缺失、损坏。\n已保留当前主题。");
        return;
    }
    keyboard_params_delete(params);
    if(!pgs_save_selection(entry->path)) {
        dialog(MESSAGE, "保存失败", "请检查存储空间和写入权限。\n当前主题未更改。");
        return;
    }
    dialog(APPLYING, "已保存主题", "正在重新打开键盘主题…");
    picker.saved_at = lv_tick_get();
}

static void choose(bool confirm)
{
    if(picker.page == ASK) {
        strcpy(picker.seen, picker.catalog.revision);
        pgs_write_data("previews/seen", picker.seen, strlen(picker.seen));
        if(confirm) {
            picker.done = picker.failed = picker.cursor = 0;
            picker.cancel                               = false;
            dialog(SCANNING, "正在扫描主题", "准备生成预览…");
            lv_obj_set_width(picker.fill, 1);
            return;
        }
    } else if(picker.page == SCANNING) {
        picker.cancel = true;
        theme_preview_cancel(&picker.job);
        return;
    }
    browse();
}

static void activate(theme_focus_t action)
{
    if(action == THEME_DESKTOP) {
        lv_anim_delete(&picker, layout_cards);
        pgs_transition_fade_out(PGS_TRANSITION_MS);
        pgs_cleanup();
    } else if(action == THEME_SCAN) {
        refresh_catalog();
        ask();
    } else
        apply();
}

static void carousel_input(lv_event_t * event)
{
    static lv_point_t start;
    static int32_t pressed_position;
    lv_indev_t * input = lv_indev_active();
    if(picker.page != BROWSE || !picker.catalog.count || !input || lv_indev_get_type(input) != LV_INDEV_TYPE_POINTER)
        return;
    lv_point_t point;
    lv_indev_get_point(input, &point);
    lv_event_code_t code = lv_event_get_code(event);
    if(code == LV_EVENT_PRESSED) {
        start            = point;
        pressed_position = picker.position == target_position() ? picker.position : -1;
        return;
    }
    int dx = point.x - start.x, dy = point.y - start.y;
    bool next;
    if(abs(dx) >= 30 || abs(dy) >= 30) {
        if(code == LV_EVENT_PRESSING) lv_indev_wait_release(input);
        if(abs(dx) <= abs(dy)) return;
        next = dx < 0;
    } else {
        /* A short, incomplete swipe is not a tap on the apply target. */
        if(code != LV_EVENT_CLICKED || abs(dx) > 10 || abs(dy) > 10) return;
        if(start.x >= CARD_X && start.x < CARD_X + CARD_W) {
            if(pressed_position == picker.position && picker.position == target_position() && point.x >= CARD_X &&
               point.x < CARD_X + CARD_W)
                apply();
            return;
        }
        next = start.x >= CARD_X + CARD_W;
    }
    if(!has_neighbor(next)) return;
    picker.focus = THEME_CAROUSEL;
    theme_picker_key(next ? LV_KEY_RIGHT : LV_KEY_LEFT);
}

static void clicked(lv_event_t * event)
{
    lv_obj_t * obj = lv_event_get_current_target(event);
    if(picker.page == BROWSE) {
        if(obj == picker.desktop.box)
            activate(THEME_DESKTOP);
        else if(obj == picker.scan.box)
            activate(THEME_SCAN);
    } else if(picker.page == ASK || picker.page == SCANNING || picker.page == MESSAGE)
        choose(obj == picker.right.box);
}

void theme_picker_key(uint32_t key)
{
    switch(picker.page) {
        case CLOSED:
            if(key == LV_KEY_ESC) theme_picker_open();
            break;
        case CLOSING:
            if(key == LV_KEY_ESC) {
                picker.page = BROWSE;
                transition(0);
            }
            break;
        case BROWSE: {
            if(key == LV_KEY_ESC)
                close_picker();
            else if(key == LV_KEY_ENTER)
                activate(picker.focus);
            else {
                unsigned previous   = picker.selected;
                theme_focus_t focus = theme_move(picker.focus, &picker.selected, picker.catalog.count, key);
                if(focus == picker.focus && previous == picker.selected) return;
                picker.focus = focus;
                if(previous != picker.selected) {
                    caption();
                    slide_cards(SLIDE_MS);
                } else
                    settle_cards();
                browse();
            }
            break;
        }
        case ASK:
            if(key == LV_KEY_ESC || key == LV_KEY_ENTER)
                choose(key == LV_KEY_ENTER && picker.confirm);
            else {
                if(key == LV_KEY_LEFT || key == LV_KEY_UP)
                    picker.confirm = false;
                else if(key == LV_KEY_RIGHT || key == LV_KEY_DOWN)
                    picker.confirm = true;
                else
                    return;
                emphasize(picker.left, !picker.confirm);
                emphasize(picker.right, picker.confirm);
            }
            break;
        case SCANNING:
        case MESSAGE:
            if(key == LV_KEY_ESC || key == LV_KEY_ENTER) choose(false);
            break;
        case APPLYING: break;
    }
}

static void finish_scan(bool storage)
{
    char detail[150];
    snprintf(detail, sizeof(detail), "已生成 %u 张，失败 %u 张。%s", picker.done - picker.failed, picker.failed,
             storage         ? "\n请检查存储空间和写入权限。"
             : picker.failed ? "\n请检查主题配置和素材后重试。"
                             : "");
    picker.focus = picker.catalog.count ? THEME_CAROUSEL : THEME_SCAN;
    reload_previews();
    browse();
    dialog(MESSAGE, storage ? "无法保存预览" : picker.cancel ? "已取消扫描" : "扫描完成", detail);
}

void theme_picker_init(lv_obj_t * theme, const char * current, const char * warning)
{
    picker.theme = theme;
    snprintf(picker.current, sizeof(picker.current), "%s", current);
    picker.warning  = warning;
    picker.fallback = warning != NULL;
    char * seen     = pgs_read_data("previews/seen");
    if(seen) {
        snprintf(picker.seen, sizeof(picker.seen), "%s", seen);
        free(seen);
    }
}

bool theme_picker_tick(void)
{
    if(picker.warning && picker.page == CLOSED) theme_picker_open();
    if(picker.page == APPLYING && lv_tick_elaps(picker.saved_at) >= 400) {
        if(pgs_get_lvgl_foreground()) theme_restart();
        dialog(MESSAGE, "主题已保存", "未能自动重启键盘主题。\n请从桌面重新打开。");
    }
    if(picker.page != SCANNING) return picker.page != CLOSED;
    if(!pgs_get_lvgl_foreground() && !picker.cancel) choose(false);
    if(picker.job.pid) {
        theme_entry_t * e       = &picker.catalog.items[picker.cursor];
        preview_result_t result = theme_preview_poll(&picker.job, e);
        if(result == PREVIEW_BUSY) return true;
        if(result != PREVIEW_CANCELLED) {
            picker.done++;
            if(result == PREVIEW_OK) {
                if(!e->cached) picker.catalog.missing--;
                e->cached = true;
            } else
                picker.failed++;
            picker.cursor++;
        }
        if(result == PREVIEW_STORAGE) {
            finish_scan(true);
            return true;
        }
    }
    while(picker.cursor < picker.catalog.count && !picker.rebuild && picker.catalog.items[picker.cursor].cached)
        picker.cursor++;
    if(picker.cancel || picker.cursor == picker.catalog.count) {
        finish_scan(false);
        return true;
    }
    theme_entry_t * entry = &picker.catalog.items[picker.cursor];
    lv_label_set_text_fmt(picker.title, "正在生成预览   %u / %u", picker.done + 1, picker.total);
    lv_label_set_text(picker.detail, entry->name);
    lv_obj_set_width(picker.fill, 1 + 357 * picker.done / picker.total);
    if(!theme_preview_start(&picker.job, entry)) {
        picker.failed++;
        picker.done++;
        picker.cursor++;
    }
    return true;
}
