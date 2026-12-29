#include "spectrum_view.h"
#include "audio_spectrum.h"
#include "pgs_utils.h"

#include <string.h>

enum spectrum_mode { BARS, MIRROR, WAVEFORM, MATRIX, WATERFALL, MODE_COUNT };

static const char * const mode_names[MODE_COUNT] = {
    [BARS] = "经典柱状",   [MIRROR] = "镜像脉冲",    [WAVEFORM] = "实时波形",
    [MATRIX] = "复古点阵", [WATERFALL] = "瀑布频谱",
};

#define HISTORY_ROWS 64
#define WAVE_HEIGHT 106
#define TIME_DIVISIONS 5
#define SPECTRUM_PERIOD_MS 40
#define WAVE_PERIOD_MS 16

static enum spectrum_mode mode;
static lv_timer_t * refresh_timer;
static lv_obj_t * mode_label;
static lv_obj_t * waterfall;
static lv_obj_t * frequency_axis;
static lv_obj_t * time_axis;
static lv_obj_t * waveform;
static lv_color32_t trace[WAVE_HEIGHT][WAVEFORM_COLUMNS];
static uint32_t heatmap[HISTORY_ROWS][SPECTRUM_BANDS];
static uint32_t palette[256];
static uint8_t history[HISTORY_ROWS][SPECTRUM_BANDS];
static int heights[SPECTRUM_BANDS];
static lv_obj_t * graph;
static lv_obj_t * play_label;
static lv_obj_t * play_dot;
static lv_obj_t * level_label;
static spectrum_snapshot_t spectrum;
static lv_color_t colors[SPECTRUM_BANDS];
static int peaks[SPECTRUM_BANDS];

/* Advance by elapsed audio time rather than jumping a whole ALSA write.
 * Never run past the newest complete column, or replay stale data after
 * switching views or a long pause. */
static void update_waveform(bool entering)
{
    static uint32_t last_tick;
    static uint64_t cursor;
    uint32_t now       = lv_tick_get();
    uint64_t available = spectrum.waveform_count * WAVEFORM_COLUMN_FRAMES;
    cursor += (uint64_t)(now - last_tick) * PLAYBACK_RATE / 1000;
    last_tick = now;
    if(entering || cursor > available ||
       available - cursor > (WAVEFORM_HISTORY - WAVEFORM_COLUMNS) * WAVEFORM_COLUMN_FRAMES)
        cursor = available;
    uint64_t right = cursor / WAVEFORM_COLUMN_FRAMES;
    unsigned first = (right + WAVEFORM_HISTORY - WAVEFORM_COLUMNS) % WAVEFORM_HISTORY;

    /* Keep the vertical scale fixed so each peak retains its shape while
     * it travels from the newest column on the right to the left edge. */
    memset(trace, 0, sizeof(trace));
    const int zero         = WAVE_HEIGHT / 2;
    const int scale        = (zero - 3) * 256;
    waveform_column_t prev = spectrum.waveform[first];
    for(unsigned x = 0; x < WAVEFORM_COLUMNS; x++) {
        waveform_column_t col = spectrum.waveform[(first + x) % WAVEFORM_HISTORY];
        /* Bridge gaps between adjacent ranges without losing short spikes. */
        int lo = LV_MIN(col.low, prev.high);
        int hi = LV_MAX(col.high, prev.low);
        prev   = col;

        /* Use 8 fractional bits to antialias the two outer pixels. */
        int top        = zero * 256 - hi * scale / 32768 - 224;
        int bottom     = zero * 256 - lo * scale / 32768 + 224;
        lv_color_t ink = colors[x * SPECTRUM_BANDS / WAVEFORM_COLUMNS];
        for(int row = top / 256; row <= bottom / 256; row++) {
            int coverage  = LV_MIN(bottom, (row + 1) * 256) - LV_MAX(top, row * 256);
            trace[row][x] = lv_color_to_32(ink, LV_MIN(coverage, 255));
        }
    }
    lv_obj_invalidate(waveform);
}

static void draw_waveform_grid(lv_layer_t * layer, const lv_area_t * box)
{
    int width  = lv_area_get_width(box) - 1;
    int height = lv_area_get_height(box);
    lv_draw_rect_dsc_t grid;
    lv_draw_rect_dsc_init(&grid);
    grid.bg_color = lv_color_hex(0x253044);
    for(int tick = 0; tick <= TIME_DIVISIONS; tick++) {
        int x            = box->x1 + tick * width / TIME_DIVISIONS;
        lv_area_t marker = {x, box->y1, x, box->y2};
        lv_draw_rect(layer, &grid, &marker);
    }
    grid.bg_color  = lv_color_hex(0x384661);
    int zero       = box->y1 + height / 2;
    lv_area_t axis = {box->x1, zero, box->x2, zero};
    lv_draw_rect(layer, &grid, &axis);
}

static void draw_matrix(lv_layer_t * layer, const lv_area_t * box)
{
    /* One column per pair of FFT bands, quantized to 15 LED rows. */
    const int cols = SPECTRUM_BANDS / 2, rows = 15;
    int w = lv_area_get_width(box);
    int h = lv_area_get_height(box);
    lv_draw_rect_dsc_t rect;
    lv_draw_rect_dsc_init(&rect);
    for(int col = 0; col < cols; col++) {
        int height = LV_MAX(heights[2 * col], heights[2 * col + 1]);
        int lit    = (height * rows + h / 2) / (h - 1);
        int x      = box->x1 + col * w / cols;
        int right  = box->x1 + (col + 1) * w / cols - 3;
        for(int row = 0; row < rows; row++) {
            lv_area_t led = {x + 1, box->y2 - (row + 1) * h / rows + 2, right, box->y2 - row * h / rows};
            rect.bg_color = lv_color_hex(row >= 12 ? 0xff535b : row >= 9 ? 0xffc54c : 0x65ed93);
            rect.bg_opa   = row < lit ? LV_OPA_COVER : LV_OPA_10;
            lv_draw_rect(layer, &rect, &led);
        }
    }
}

static void spectrum_draw(lv_event_t * event)
{
    lv_layer_t * layer = lv_event_get_layer(event);
    lv_area_t box;
    lv_obj_get_coords(graph, &box);
    if(mode == WATERFALL) return;
    if(mode == WAVEFORM) {
        draw_waveform_grid(layer, &box);
        return;
    }
    if(mode == MATRIX) {
        draw_matrix(layer, &box);
        return;
    }
    int w = lv_area_get_width(&box);
    int h = lv_area_get_height(&box);
    lv_draw_rect_dsc_t rect;
    lv_draw_rect_dsc_init(&rect);
    rect.bg_opa   = LV_OPA_COVER;
    rect.bg_color = lv_color_hex(0x253044);
    for(int i = 0; i < 4; i++) {
        int y          = box.y1 + i * h / 4;
        lv_area_t line = {box.x1, y, box.x2, y};
        lv_draw_rect(layer, &rect, &line);
    }

    for(int i = 0; i < SPECTRUM_BANDS; i++) {
        int x         = box.x1 + i * w / SPECTRUM_BANDS;
        int height    = heights[i];
        lv_area_t bar = {x + 1, box.y2 - height, box.x1 + (i + 1) * w / SPECTRUM_BANDS - 2, box.y2};
        if(mode == MIRROR) {
            int mid  = box.y1 + h / 2;
            int half = LV_MAX(1, height / 2);
            bar.y1   = mid - half;
            bar.y2   = mid + half;
            rect.bg_color =
                lv_color_mix(lv_color_hex(0xeb55cf), lv_color_hex(0xffc65a), i * 255 / (SPECTRUM_BANDS - 1));
            rect.radius = LV_RADIUS_CIRCLE;
            lv_draw_rect(layer, &rect, &bar);
            continue;
        }
        rect.bg_color = colors[i];
        rect.radius   = 2;
        lv_draw_rect(layer, &rect, &bar);
        if(peaks[i] > height + 2) {
            rect.radius = 0;
            bar.y1 = bar.y2 = box.y2 - peaks[i];
            lv_draw_rect(layer, &rect, &bar);
        }
    }
}

static void update_waterfall(void)
{
    /* Upscale a small texture, not thousands of individual LVGL objects. */
    for(int y = 0; y < HISTORY_ROWS; y++)
        for(int x = 0; x < SPECTRUM_BANDS; x++) heatmap[y][x] = palette[history[y][x]];
    lv_obj_invalidate(waterfall);
}

void spectrum_view_step(int direction)
{
    mode = (mode + (direction < 0 ? MODE_COUNT - 1 : 1)) % MODE_COUNT;
    lv_label_set_text(mode_label, mode_names[mode]);
    lv_obj_update_flag(frequency_axis, LV_OBJ_FLAG_HIDDEN, mode == WAVEFORM);
    lv_obj_update_flag(time_axis, LV_OBJ_FLAG_HIDDEN, mode != WAVEFORM);
    lv_obj_update_flag(waveform, LV_OBJ_FLAG_HIDDEN, mode != WAVEFORM);
    lv_obj_update_flag(waterfall, LV_OBJ_FLAG_HIDDEN, mode != WATERFALL);
    lv_timer_set_period(refresh_timer, mode == WAVEFORM ? WAVE_PERIOD_MS : SPECTRUM_PERIOD_MS);
    if(mode == WAVEFORM) {
        audio_spectrum_snapshot(&spectrum);
        update_waveform(true);
    }
    if(mode == WATERFALL) update_waterfall();
    lv_obj_invalidate(graph);
}

static void update_spectrum(lv_timer_t * timer)
{
    static uint32_t last_tick, last_bands;
    static bool was_playing;
    audio_spectrum_snapshot(&spectrum);
    uint32_t now = lv_tick_get();
    if(mode == WAVEFORM) {
        update_waveform(false);
        /* The faster trace timer must not accelerate the waterfall. */
        if(was_playing == spectrum.playing && now - last_bands < SPECTRUM_PERIOD_MS) return;
    }
    last_bands = now;
    /* Keep history warm across mode changes; the newest row is at the bottom. */
    memmove(history, history + 1, sizeof(history) - sizeof(history[0]));
    int h = lv_obj_get_height(graph) - 1;
    for(int i = 0; i < SPECTRUM_BANDS; i++) {
        int height                   = (int)(spectrum.bands[i] * h);
        history[HISTORY_ROWS - 1][i] = (uint8_t)(spectrum.bands[i] * 255);
        heights[i]                   = LV_MAX(heights[i] - LV_MAX(1, h / 18), height);
        peaks[i]                     = LV_MAX(peaks[i] - 1, height);
    }
    if(mode == WATERFALL)
        update_waterfall();
    else if(mode != WAVEFORM)
        lv_obj_invalidate(graph);

    if(was_playing != spectrum.playing) {
        lv_color_t color = lv_color_hex(spectrum.playing ? 0x53e5bd : 0xffb052);
        lv_label_set_text(play_label, spectrum.playing ? "PLAYING" : "IDLE");
        lv_obj_set_style_text_color(play_label, color, 0);
        lv_obj_set_style_bg_color(play_dot, color, 0);
    }
    if(was_playing != spectrum.playing || now - last_tick >= 150) {
        last_tick = now;
        if(spectrum.playing && spectrum.rms_db > -100)
            lv_label_set_text_fmt(level_label, "%d dBFS", spectrum.rms_db);
        else
            lv_label_set_text(level_label, "-- dBFS");
    }
    was_playing = spectrum.playing;
}

static lv_obj_t * caption(lv_obj_t * parent, const char * text, const lv_font_t * font, uint32_t color,
                          lv_align_t align, int x, int y)
{
    lv_obj_t * label = lv_label_create(parent);
    lv_obj_set_style_text_font(label, font, 0);
    lv_obj_set_style_text_color(label, lv_color_hex(color), 0);
    lv_label_set_text(label, text);
    lv_obj_align(label, align, x, y);
    return label;
}

static lv_obj_t * keycap_create(lv_obj_t * parent, int x, const char * key)
{
    lv_obj_t * keycap = caption(parent, key, &lv_font_montserrat_12, 0xe1ebff, LV_ALIGN_BOTTOM_MID, x, -12);
    lv_obj_set_style_pad_hor(keycap, 7, 0);
    lv_obj_set_style_pad_ver(keycap, 3, 0);
    lv_obj_set_style_radius(keycap, 5, 0);
    lv_obj_set_style_bg_color(keycap, lv_color_hex(0x25334b), 0);
    lv_obj_set_style_bg_opa(keycap, LV_OPA_COVER, 0);
    return keycap;
}

static void shortcut(lv_obj_t * parent, int x, const char * key, const char * action)
{
    lv_obj_t * keycap = keycap_create(parent, x, key);
    lv_obj_update_layout(keycap);
    caption(parent, action, base_font_16, 0xc2cfe4, LV_ALIGN_BOTTOM_MID, x + (int)lv_obj_get_width(keycap) / 2 + 24,
            -13);
}

static lv_obj_t * axis_create(lv_obj_t * parent)
{
    lv_obj_t * axis = lv_obj_create(parent);
    lv_obj_remove_style_all(axis);
    lv_obj_set_size(axis, lv_pct(100), lv_pct(100));
    lv_obj_clear_flag(axis, LV_OBJ_FLAG_CLICKABLE | LV_OBJ_FLAG_SCROLLABLE);
    return axis;
}

static lv_obj_t * plot_canvas(void * pixels, int w, int h, lv_color_format_t format)
{
    lv_obj_t * canvas = lv_canvas_create(graph);
    lv_canvas_set_buffer(canvas, pixels, w, h, format);
    lv_obj_set_size(canvas, lv_pct(100), lv_pct(100));
    lv_image_set_inner_align(canvas, LV_IMAGE_ALIGN_STRETCH);
    lv_obj_add_flag(canvas, LV_OBJ_FLAG_HIDDEN);
    return canvas;
}

void spectrum_view_create(lv_obj_t * parent)
{
    play_dot = lv_obj_create(parent);
    lv_obj_remove_style_all(play_dot);
    lv_obj_set_size(play_dot, 8, 8);
    lv_obj_set_style_radius(play_dot, LV_RADIUS_CIRCLE, 0);
    lv_obj_set_style_bg_opa(play_dot, LV_OPA_COVER, 0);
    lv_obj_set_style_bg_color(play_dot, lv_color_hex(0xffb052), 0);
    lv_obj_align(play_dot, LV_ALIGN_TOP_LEFT, 24, 27);
    play_label  = caption(parent, "IDLE", &lv_font_montserrat_14, 0xffb052, LV_ALIGN_TOP_LEFT, 40, 22);
    level_label = caption(parent, "-- dBFS", &lv_font_montserrat_14, 0xc2cfe4, LV_ALIGN_TOP_RIGHT, -24, 22);

    graph = lv_obj_create(parent);
    lv_obj_remove_style_all(graph);
    lv_obj_set_size(graph, lv_pct(90), lv_pct(44));
    lv_obj_align(graph, LV_ALIGN_TOP_MID, 0, 61);
    lv_obj_clear_flag(graph, LV_OBJ_FLAG_CLICKABLE | LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_add_event_cb(graph, spectrum_draw, LV_EVENT_DRAW_MAIN, NULL);
    lv_obj_update_layout(graph);

    for(int i = 0; i < SPECTRUM_BANDS; i++) {
        colors[i] = lv_color_mix(lv_color_hex(0xba8bff), lv_color_hex(0x37e2c3), i * 255 / (SPECTRUM_BANDS - 1));
    }
    frequency_axis = axis_create(parent);
    time_axis      = axis_create(parent);
    lv_obj_add_flag(time_axis, LV_OBJ_FLAG_HIDDEN);
    int tick_y = lv_obj_get_y(graph) + lv_obj_get_height(graph) + 7;
    static const struct
    {
        int hz;
        const char * text;
    } ticks[] = {{0, "0"}, {250, "250"}, {1000, "1k"}, {3000, "3k"}, {8000, "8k"}, {24000, "24k Hz"}};
    for(unsigned i = 0; i < sizeof(ticks) / sizeof(ticks[0]); i++) {
        int x = (int)((audio_spectrum_band_position(ticks[i].hz) - 0.5f) * lv_obj_get_width(graph));
        caption(frequency_axis, ticks[i].text, &lv_font_montserrat_12, 0x93a5c0, LV_ALIGN_TOP_MID, x, tick_y);
    }
    for(int i = 0; i <= TIME_DIVISIONS; i++) {
        int x           = (2 * i - TIME_DIVISIONS) * (lv_obj_get_width(graph) - 1) / (2 * TIME_DIVISIONS);
        lv_obj_t * tick = caption(time_axis, "", &lv_font_montserrat_12, 0x93a5c0, LV_ALIGN_TOP_MID, x, tick_y);
        int ms          = (i - TIME_DIVISIONS) * WAVEFORM_MS / TIME_DIVISIONS;
        lv_label_set_text_fmt(tick, "%d%s", ms, i == TIME_DIVISIONS ? " ms" : "");
    }
    static const uint32_t stops[] = {0x0b101d, 0x32286f, 0x9a399f, 0xfb6865, 0xffec86};
    for(int i = 0; i < 256; i++) {
        int j = i / 64;
        palette[i] =
            lv_color_to_u32(lv_color_mix(lv_color_hex(stops[j + 1]), lv_color_hex(stops[j]), i % 64 * 255 / 63));
    }
    waterfall = plot_canvas(heatmap, SPECTRUM_BANDS, HISTORY_ROWS, LV_COLOR_FORMAT_XRGB8888);
    waveform  = plot_canvas(trace, WAVEFORM_COLUMNS, WAVE_HEIGHT, LV_COLOR_FORMAT_ARGB8888);

    shortcut(parent, -214, "Enter", "换色");
    keycap_create(parent, -58, LV_SYMBOL_LEFT);
    mode_label = caption(parent, mode_names[mode], base_font_16, 0xe1ebff, LV_ALIGN_BOTTOM_MID, 0, -13);
    keycap_create(parent, 58, LV_SYMBOL_RIGHT);
    shortcut(parent, 165, "Esc", "返回");
    refresh_timer = lv_timer_create(update_spectrum, SPECTRUM_PERIOD_MS, NULL);
}
