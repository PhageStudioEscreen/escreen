#include "tone_page.h"
#include "bell.h"
#include "ui.h"

enum { ROWS = 5 };
static lv_obj_t *panel, *back, *cycle, *cycle_text, *badge, *number, *title, *wave, *length;
static lv_obj_t *listen, *listen_text, *use, *previous, *next, *page_number, *divider;
static lv_obj_t *rows[ROWS], *indices[ROWS], *names[ROWS], *check[ROWS], *stripe[ROWS];
static int saved, cursor, played_bars;
static uint32_t started;
static bool playing, continuous;

static int pages(void)
{
    return (tones_count() + ROWS - 1) / ROWS;
}

static void draw_wave(lv_event_t * e)
{
    const tone_t * tone = tone_at(cursor);
    if(!tone) return;
    lv_area_t area;
    lv_obj_get_coords(wave, &area);
    lv_draw_line_dsc_t line;
    lv_draw_line_dsc_init(&line);
    line.width       = 3;
    line.round_start = line.round_end = 1;
    for(int i = 0; i < TONE_BARS; i++) {
        line.color = lv_color_hex(i < played_bars ? ui_theme()->accent : ui_theme()->dim);
        line.p1.x = line.p2.x = area.x1 + 2 + i * 5;
        line.p1.y             = area.y1 + 30 - tone->bars[i];
        line.p2.y             = area.y1 + 31 + tone->bars[i];
        lv_draw_line(lv_event_get_layer(e), &line);
    }
}

static void show(void)
{
    const tone_t * tone = tone_at(cursor);
    unsigned color      = ui_theme()->accent;
    background(badge, color);
    background(use, color);
    lv_label_set_text_fmt(number, "%02d", cursor + 1);
    lv_label_set_text(title, tone->title);
    unsigned tenths = (tone->duration_ms + 50) / 100;
    lv_label_set_text_fmt(length, "%u.%u s", tenths / 10, tenths % 10);
    lv_label_set_text(listen_text, playing ? "停止" : "试听");
    lv_label_set_text(cycle_text, continuous ? "停止连播" : "全部连播");
    text_color(cycle_text, continuous ? color : WHITE);
    lv_obj_invalidate(wave);

    int page = cursor / ROWS;
    lv_label_set_text_fmt(page_number, "%d  /  %d", page + 1, pages());
    for(int i = 0; i < ROWS; i++) {
        int index           = page * ROWS + i;
        const tone_t * item = tone_at(index);
        lv_obj_update_flag(rows[i], LV_OBJ_FLAG_HIDDEN, !item);
        if(!item) continue;
        bool active = cursor == index;
        lv_label_set_text_fmt(indices[i], "%02d", index + 1);
        lv_label_set_text(names[i], item->title);
        text_color(indices[i], active ? color : MUTED);
        text_color(names[i], active ? WHITE : MUTED);
        background(rows[i], active ? ui_theme()->selected : ui_theme()->canvas);
        background(stripe[i], color);
        lv_obj_update_flag(stripe[i], LV_OBJ_FLAG_HIDDEN, !active);
        lv_obj_update_flag(check[i], LV_OBJ_FLAG_HIDDEN, index != saved);
    }
}

static void preview(int index, bool all)
{
    cursor      = index;
    continuous  = all;
    playing     = true;
    started     = lv_tick_get();
    played_bars = 0;
    bell_play(tone_at(cursor));
    show();
}

static void stop_preview(void)
{
    bell_stop();
    playing = continuous = false;
    played_bars          = TONE_BARS;
    show();
}

void tone_page_tick(void)
{
    if(bell_failed()) {
        stop_preview();
        lv_label_set_text(listen_text, "播放失败");
        return;
    }
    if(!playing && !continuous) return;
    uint32_t age      = lv_tick_elaps(started);
    uint32_t duration = tone_at(cursor)->duration_ms;
    int progress      = age >= duration ? TONE_BARS : (int)(age * TONE_BARS / duration);
    if(progress != played_bars) {
        played_bars = progress;
        lv_obj_invalidate(wave);
    }
    if(playing && age >= duration) {
        playing = false;
        if(cursor + 1 == tones_count()) continuous = false;
        lv_label_set_text(listen_text, "试听");
        if(!continuous) show();
    }
    if(continuous && age >= LV_MAX(3000u, duration + 250u)) preview(cursor + 1, true);
}

void tone_page_open(int current)
{
    if(!tone_at(current)) return;
    bell_stop();
    const ui_theme_t * theme = ui_theme();
    background(panel, theme->canvas);
    background(wave, theme->canvas);
    background(divider, theme->control);
    background(back, theme->panel);
    background(listen, theme->panel);
    background(cycle, theme->panel);
    background(previous, theme->panel);
    background(next, theme->panel);
    for(int i = 0; i < ROWS; i++) text_color(check[i], theme->accent);
    saved = cursor = current;
    playing = continuous = false;
    played_bars          = TONE_BARS;
    show();
    lv_obj_remove_flag(panel, LV_OBJ_FLAG_HIDDEN);
}

bool tone_page_visible(void)
{
    return panel && !lv_obj_has_flag(panel, LV_OBJ_FLAG_HIDDEN);
}

void tone_page_close(void)
{
    bell_stop();
    playing = continuous = false;
    lv_obj_add_flag(panel, LV_OBJ_FLAG_HIDDEN);
}

const tone_t * tone_page_input(lv_obj_t * obj, uint32_t key)
{
    int n = tones_count();
    if(obj == back || key == LV_KEY_ESC) {
        tone_page_close();
    } else if(obj == use || key == LV_KEY_ENTER) {
        tone_page_close();
        return tone_at(cursor);
    } else if(obj == cycle || key == 'a' || key == 'A') {
        if(continuous)
            stop_preview();
        else
            preview(0, true);
    } else if(obj == listen || key == ' ') {
        if(playing)
            stop_preview();
        else
            preview(cursor, false);
    } else if(key == LV_KEY_UP || key == LV_KEY_DOWN) {
        preview((cursor + (key == LV_KEY_UP ? n - 1 : 1)) % n, false);
    } else if(obj == previous || obj == next || key == LV_KEY_LEFT || key == LV_KEY_RIGHT) {
        int delta = obj == previous || key == LV_KEY_LEFT ? -1 : 1;
        int page  = (cursor / ROWS + pages() + delta) % pages();
        preview(page * ROWS, false);
    } else {
        for(int i = 0; i < ROWS; i++) {
            int index = cursor / ROWS * ROWS + i;
            if(obj == rows[i] && index < n) {
                preview(index, false);
                break;
            }
        }
    }
    return NULL;
}

static lv_obj_t * left_label(lv_obj_t * parent, const lv_font_t * font, int x, int width)
{
    lv_obj_t * obj = label(parent, "", font, WHITE, 0, 0);
    lv_obj_set_width(obj, width);
    lv_label_set_long_mode(obj, LV_LABEL_LONG_DOT);
    lv_obj_align(obj, LV_ALIGN_LEFT_MID, x, 0);
    return obj;
}

void tone_page_init(lv_obj_t * screen)
{
    panel = box(screen, 0, 0, 536, 240, 0, INK);
    lv_obj_add_flag(panel, LV_OBJ_FLAG_CLICKABLE | LV_OBJ_FLAG_HIDDEN);
    back = button(panel, 13, 11, 38, 34, PANEL);
    label(back, LV_SYMBOL_LEFT, &lv_font_montserrat_16, WHITE, 0, 0);
    label(panel, "铃声试听", base_font_20, WHITE, -165, -92);
    cycle      = button(panel, 200, 11, 96, 34, PANEL);
    cycle_text = label(cycle, "", base_font_16, WHITE, 0, 0);
    badge      = box(panel, 16, 60, 49, 34, 9, ui_theme()->accent);
    number     = label(badge, "", &lv_font_montserrat_20, INK, 0, 0);
    title      = left_label(panel, base_font_24, 78, 218);
    lv_obj_set_y(title, -44);
    lv_label_set_long_mode(title, LV_LABEL_LONG_SCROLL_CIRCULAR);
    wave = box(panel, 16, 99, 280, 62, 0, INK);
    lv_obj_add_event_cb(wave, draw_wave, LV_EVENT_DRAW_MAIN, NULL);
    label(panel, "上下试听   左右翻页", base_font_14, MUTED, -190, 51);
    length      = label(panel, "", &lv_font_montserrat_14, MUTED, 4, 51);
    listen      = button(panel, 16, 188, 110, 42, PANEL);
    listen_text = label(listen, "试听", base_font_18, WHITE, 0, 0);
    use         = button(panel, 136, 188, 160, 42, ui_theme()->accent);
    label(use, "设为铃声", base_font_18, INK, 0, 0);
    divider = box(panel, 311, 12, 1, 216, 0, ui_theme()->control);
    for(int i = 0; i < ROWS; i++) {
        rows[i]    = button(panel, 322, 8 + i * 38, 202, 36, INK);
        stripe[i]  = box(rows[i], 0, 6, 4, 24, 2, ui_theme()->accent);
        indices[i] = label(rows[i], "", &lv_font_montserrat_16, MUTED, -76, 0);
        names[i]   = left_label(rows[i], base_font_18, 49, 122);
        check[i]   = label(rows[i], LV_SYMBOL_OK, &lv_font_montserrat_16, ui_theme()->accent, 81, 0);
    }
    previous = button(panel, 323, 200, 51, 32, PANEL);
    next     = button(panel, 472, 200, 51, 32, PANEL);
    label(previous, LV_SYMBOL_LEFT, &lv_font_montserrat_14, WHITE, 0, 0);
    label(next, LV_SYMBOL_RIGHT, &lv_font_montserrat_14, WHITE, 0, 0);
    page_number = label(panel, "", &lv_font_montserrat_16, MUTED, 155, 96);
}
