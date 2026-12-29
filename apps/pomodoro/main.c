#include <unistd.h>
#include "pgs_modules.h"
#include "pgs_utils.h"
#include "pgs_startup.h"
#include "pgs_transition.h"
#include "bell.h"
#include "preferences.h"

#include "ui.h"
#include "tone_page.h"
#include <string.h>

static const ui_theme_t themes[PHASES] = {
    /*             accent    selected  dim       ticks     canvas    panel     control */
    [FOCUS]       = {0xff7967, 0x482a29, 0x70413e, 0xb67c73, 0x171316, 0x2c2428, 0x413438},
    [SHORT_BREAK] = {0x68dfb8, 0x193e35, 0x346357, 0x6aab9f, 0x0e1819, 0x1c2d2e, 0x2c4240},
    [LONG_BREAK]  = {0x8bbbff, 0x233953, 0x3a5579, 0x789aca, 0x101621, 0x202c3e, 0x32425b},
};
static const char * names[PHASES] = {"专注", "短休", "长休"};
enum { INTERVAL_ROW = PHASES, BELL_ROW, SETTINGS_ROWS };
static pomodoro_t clock_state;
static lv_group_t * keys;
static lv_group_t * back;
static const lv_image_dsc_t * logos[PHASES];
static lv_obj_t *face, *logo, *audio, *toggle;
static lv_obj_t *ring, *digits[4], *status, *marks[MAX_ROUNDS];
static lv_obj_t *home, *count, *sound, *mode[PHASES], *length[PHASES], *mode_name[PHASES];
static lv_obj_t *primary, *symbol, *action, *reset, *gear, *hint, *hint_icon;
static lv_obj_t *settings, *done, *row[SETTINGS_ROWS], *minus[BELL_ROW], *plus[BELL_ROW];
static lv_obj_t *value[BELL_ROW], *bell_switch, *audition, *tone_name, *settings_help;
static bool editing, dirty, in_back;
static int selected;
static const char * notice;
static uint32_t notice_start;

static void input(lv_event_t * event);

const ui_theme_t * ui_theme(void)
{
    return &themes[clock_state.phase];
}

void text_color(lv_obj_t * obj, unsigned color)
{
    lv_obj_set_style_text_color(obj, lv_color_hex(color), 0);
}

void background(lv_obj_t * obj, unsigned color)
{
    lv_obj_set_style_bg_color(obj, lv_color_hex(color), 0);
}

lv_obj_t * label(lv_obj_t * parent, const char * text, const lv_font_t * font, unsigned color, int x, int y)
{
    lv_obj_t * obj = lv_label_create(parent);
    lv_obj_set_style_text_font(obj, font, 0);
    text_color(obj, color);
    lv_label_set_text(obj, text);
    lv_obj_align(obj, LV_ALIGN_CENTER, x, y);
    return obj;
}

lv_obj_t * box(lv_obj_t * parent, int x, int y, int w, int h, int radius, unsigned color)
{
    lv_obj_t * obj = lv_obj_create(parent);
    lv_obj_remove_style_all(obj);
    lv_obj_remove_flag(obj, LV_OBJ_FLAG_SCROLLABLE | LV_OBJ_FLAG_CLICKABLE | LV_OBJ_FLAG_CLICK_FOCUSABLE);
    lv_obj_set_pos(obj, x, y);
    lv_obj_set_size(obj, w, h);
    lv_obj_set_style_radius(obj, radius, 0);
    lv_obj_set_style_bg_opa(obj, LV_OPA_COVER, 0);
    background(obj, color);
    return obj;
}

lv_obj_t * button(lv_obj_t * parent, int x, int y, int w, int h, unsigned color)
{
    lv_obj_t * obj = box(parent, x, y, w, h, 14, color);
    lv_obj_add_flag(obj, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_set_style_opa(obj, LV_OPA_70, LV_STATE_PRESSED);
    lv_obj_add_event_cb(obj, input, LV_EVENT_CLICKED, NULL);
    return obj;
}

static void dial_ticks(lv_event_t * event)
{
    lv_draw_line_dsc_t line;
    lv_draw_line_dsc_init(&line);
    line.color = lv_color_hex(ui_theme()->ticks);
    for(int angle = 0; angle < 360; angle += 6) {
        int dx = lv_trigo_cos(angle), dy = lv_trigo_sin(angle);
        int r      = angle % 30 ? 85 : 82;
        line.width = angle % 30 ? 1 : 2;
        line.opa   = angle % 30 ? LV_OPA_50 : LV_OPA_90;
        line.p1.x  = 120 + dx * r / LV_TRIGO_SIN_MAX;
        line.p1.y  = 120 + dy * r / LV_TRIGO_SIN_MAX;
        line.p2.x  = 120 + dx * 88 / LV_TRIGO_SIN_MAX;
        line.p2.y  = 120 + dy * 88 / LV_TRIGO_SIN_MAX;
        lv_draw_line(lv_event_get_layer(event), &line);
    }
}

static void build_dial(lv_obj_t * screen)
{
    face = box(screen, 17, 17, 206, 206, LV_RADIUS_CIRCLE, PANEL);
    lv_obj_set_style_bg_grad_dir(face, LV_GRAD_DIR_VER, 0);
    lv_obj_add_event_cb(face, dial_ticks, LV_EVENT_DRAW_MAIN, NULL);

    ring = lv_arc_create(face);
    lv_obj_remove_style_all(ring);
    lv_obj_set_size(ring, 206, 206);
    lv_obj_remove_flag(ring, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_set_style_bg_opa(ring, LV_OPA_TRANSP, LV_PART_KNOB);
    lv_obj_set_style_arc_width(ring, 9, LV_PART_MAIN);
    lv_obj_set_style_arc_width(ring, 9, LV_PART_INDICATOR);
    lv_obj_set_style_arc_rounded(ring, true, LV_PART_INDICATOR);
    lv_arc_set_rotation(ring, 270);
    lv_arc_set_bg_angles(ring, 0, 360);
    lv_arc_set_range(ring, 0, 360);
    status = label(face, "", base_font_18, ui_theme()->accent, 0, -44);
    /* Fixed digit slots keep the colon still as narrow 1s come and go. */
    const int offsets[] = {-53, -21, 21, 53};
    label(face, ":", &lv_font_montserrat_48, WHITE, 0, 0);
    for(int i = 0; i < 4; i++) digits[i] = label(face, "", &lv_font_montserrat_48, WHITE, offsets[i], 0);
    for(int i = 0; i < MAX_ROUNDS; i++) marks[i] = box(face, 0, 144, 17, 6, 3, PANEL);
}

static void build_home(lv_obj_t * screen)
{
    home = box(screen, 240, 0, 276, 240, 0, INK);
    char path[PGS_PATH_MAX];
    const char * files[PHASES] = {"resources/focus.png", "resources/short.png", "resources/long.png"};
    for(int i = 0; i < PHASES; i++) {
        if(pgs_path_join(path, pgs_paths()->dir, files[i]))
            logos[i] = pgs_libpng_decode(path);
    }
    logo = lv_image_create(home);
    lv_image_set_scale(logo, 104);
    lv_obj_set_pos(logo, -29, -14);
    label(home, "番茄钟", base_font_24, WHITE, -58, -86);
    count = label(home, "", base_font_16, MUTED, 46, -85);
    audio = button(home, 236, 14, 40, 40, PANEL);
    sound = label(audio, "", &lv_font_montserrat_18, ui_theme()->accent, 0, 0);

    for(int i = 0; i < PHASES; i++) {
        mode[i]      = button(home, 95 * i, 63, 86, 65, PANEL);
        mode_name[i] = label(mode[i], names[i], base_font_18, WHITE, 0, -12);
        length[i]    = label(mode[i], "", base_font_16, MUTED, 0, 12);
    }
    primary = button(home, 0, 141, 150, 52, ui_theme()->accent);
    symbol  = label(primary, "", &lv_font_montserrat_16, INK, -47, 0);
    action  = label(primary, "", base_font_20, INK, 13, 0);
    reset   = button(home, 160, 141, 53, 52, PANEL);
    label(reset, LV_SYMBOL_REFRESH, &lv_font_montserrat_20, WHITE, 0, 0);
    gear = button(home, 223, 141, 53, 52, PANEL);
    label(gear, LV_SYMBOL_SETTINGS, &lv_font_montserrat_22, WHITE, 0, 0);
    hint_icon = label(home, "", &lv_font_montserrat_14, MUTED, -119, 96);
    hint      = label(home, "", base_font_16, MUTED, -65, 96);
    label(home, LV_SYMBOL_UP, &lv_font_montserrat_16, MUTED, -13, 96);
    label(home, "设置", base_font_16, MUTED, 19, 96);
    label(home, LV_SYMBOL_DOWN, &lv_font_montserrat_16, MUTED, 74, 96);
    label(home, "重置", base_font_16, MUTED, 106, 96);
}

static void build_settings(lv_obj_t * screen)
{
    settings_help = label(screen, "上下选  左右调", base_font_14, MUTED, -148, 44);
    settings      = box(screen, 240, 0, 276, 240, 0, INK);
    label(settings, "计时设置", base_font_20, WHITE, -92, -96);
    done = button(settings, 198, 7, 78, 34, ui_theme()->accent);
    label(done, "完成", base_font_18, INK, 0, 0);
    for(int i = 0; i < SETTINGS_ROWS; i++) {
        row[i]             = box(settings, 0, 46 + i * 38, 276, 35, 11, PANEL);
        const char * title = i < PHASES ? names[i] : i == INTERVAL_ROW ? "长休间隔" : "响铃";
        label(row[i], title, i == INTERVAL_ROW ? base_font_16 : base_font_18, WHITE, -97, 0);
        if(i < BELL_ROW) {
            minus[i] = button(row[i], 82, 0, 44, 35, ui_theme()->control);
            plus[i]  = button(row[i], 232, 0, 44, 35, ui_theme()->control);
            lv_obj_add_event_cb(minus[i], input, LV_EVENT_LONG_PRESSED_REPEAT, NULL);
            lv_obj_add_event_cb(plus[i], input, LV_EVENT_LONG_PRESSED_REPEAT, NULL);
            label(minus[i], LV_SYMBOL_MINUS, &lv_font_montserrat_14, WHITE, 0, 0);
            label(plus[i], LV_SYMBOL_PLUS, &lv_font_montserrat_14, WHITE, 0, 0);
            value[i] = label(row[i], "", base_font_18, WHITE, 41, 0);
        }
    }
    audition  = button(row[BELL_ROW], 76, 0, 130, 35, ui_theme()->control);
    tone_name = label(audition, "", base_font_16, WHITE, -10, 0);
    lv_obj_set_width(tone_name, 96);
    lv_obj_set_style_text_align(tone_name, LV_TEXT_ALIGN_CENTER, 0);
    lv_label_set_long_mode(tone_name, LV_LABEL_LONG_DOT);
    label(audition, LV_SYMBOL_RIGHT, &lv_font_montserrat_14, MUTED, 50, 0);
    toggle      = button(row[BELL_ROW], 211, 0, 65, 35, ui_theme()->control);
    bell_switch = label(toggle, "", base_font_16, ui_theme()->accent, 0, 0);
}

static void message(const char * text)
{
    notice       = text;
    notice_start = lv_tick_get();
}

static void update_time(void)
{
    unsigned seconds  = (clock_state.remaining + 999) / 1000;
    unsigned number[] = {seconds / 600, seconds / 60 % 10, seconds % 60 / 10, seconds % 10};
    for(int i = 0; i < 4; i++) {
        char digit[] = {(char)('0' + number[i]), 0};
        if(lv_label_get_text(digits[i])[0] != digit[0]) lv_label_set_text(digits[i], digit);
    }
    lv_arc_set_value(ring, (int)((uint64_t)clock_state.remaining * 360 / clock_state.duration));
}

static const tone_t * chosen_tone(void)
{
    return tone_at(tone_index(clock_state.prefs.tone));
}

/* Apply static surfaces only when the phase changes, including automatic
 * handoffs. Dynamic elements (progress, mute and selection) use the same theme. */
static void apply_theme(void)
{
    static const ui_theme_t * applied;
    const ui_theme_t * theme = ui_theme();
    if(theme == applied) return;
    applied = theme;

    background(lv_screen_active(), theme->canvas);
    background(home, theme->canvas);
    background(settings, theme->canvas);
    background(face, theme->panel);
    lv_obj_set_style_bg_grad_color(face, lv_color_hex(theme->canvas), 0);
    lv_obj_set_style_arc_color(ring, lv_color_hex(theme->control), LV_PART_MAIN);
    lv_obj_set_style_arc_color(ring, lv_color_hex(theme->accent), LV_PART_INDICATOR);
    text_color(status, theme->accent);
    background(primary, theme->accent);
    background(audio, theme->panel);
    background(reset, theme->panel);
    background(gear, theme->panel);
    text_color(lv_obj_get_child(reset, 0), theme->accent);
    text_color(lv_obj_get_child(gear, 0), theme->accent);
    const lv_image_dsc_t * icon = logos[clock_state.phase];
    if(icon || logos[FOCUS]) lv_image_set_src(logo, icon ? icon : logos[FOCUS]);

    background(done, theme->accent);
    for(int i = 0; i < BELL_ROW; i++) {
        background(minus[i], theme->control);
        background(plus[i], theme->control);
    }
    background(audition, theme->control);
    background(toggle, theme->control);
}

static void render(void)
{
    const pomodoro_t * t = &clock_state;
    bool running = t->state == RUNNING, paused = t->state == PAUSED, finished = t->state == FINISHED;
    apply_theme();
    const ui_theme_t * theme = ui_theme();
    lv_obj_update_flag(settings_help, LV_OBJ_FLAG_HIDDEN, !editing);
    lv_obj_update_flag(home, LV_OBJ_FLAG_HIDDEN, editing);
    lv_obj_update_flag(settings, LV_OBJ_FLAG_HIDDEN, !editing);
    update_time();
    if(notice)
        lv_label_set_text(status, notice);
    else if(paused)
        lv_label_set_text(status, "已暂停");
    else if(finished)
        lv_label_set_text(status, t->phase == FOCUS ? "休息结束" : "专注完成");
    else if(running)
        lv_label_set_text(status, t->phase == FOCUS ? "专注中" : "休息中");
    else
        lv_label_set_text_fmt(status, "准备%s", names[t->phase]);

    int rounds = t->prefs.rounds;
    int filled = t->completed % rounds;
    if(!filled && t->completed && t->phase != FOCUS) filled = rounds;
    int gap   = rounds <= 4 ? 8 : 4;
    int width = LV_MIN(17, (92 + gap) / rounds - gap);
    int start = (206 - rounds * (width + gap) + gap) / 2;
    for(int i = 0; i < MAX_ROUNDS; i++) {
        lv_obj_update_flag(marks[i], LV_OBJ_FLAG_HIDDEN, editing || i >= rounds);
        if(editing || i >= rounds) continue;
        lv_obj_set_width(marks[i], width);
        lv_obj_set_x(marks[i], start + i * (width + gap));
        background(marks[i], i < filled ? theme->accent : theme->dim);
    }
    if(editing) {
        for(int i = 0; i < SETTINGS_ROWS; i++) {
            bool active = i == selected;
            background(row[i], active ? theme->selected : theme->panel);
            text_color(lv_obj_get_child(row[i], 0), active ? theme->accent : WHITE);
            if(i == BELL_ROW) break;
            bool interval = i == INTERVAL_ROW;
            int n         = interval ? rounds : t->prefs.minutes[i];
            int limit     = interval ? MAX_ROUNDS : MAX_MINUTES;
            lv_label_set_text_fmt(value[i], interval ? "每 %d 轮" : "%d 分钟", n);
            lv_obj_set_style_opa(minus[i], n == 1 ? LV_OPA_40 : LV_OPA_COVER, 0);
            lv_obj_set_style_opa(plus[i], n == limit ? LV_OPA_40 : LV_OPA_COVER, 0);
        }
        const tone_t * tone = chosen_tone();
        lv_label_set_text(tone_name, tone ? tone->title : "内置提示音");
        lv_label_set_text(settings_help, selected == BELL_ROW ? "回车试听  左右开关" : "上下选  左右调");
        lv_label_set_text(bell_switch, t->prefs.bell ? "已开启" : "已关闭");
        text_color(bell_switch, t->prefs.bell ? theme->accent : MUTED);
        return;
    }

    lv_label_set_text_fmt(count, "今日 %d 轮", t->completed);
    lv_label_set_text(sound, t->prefs.bell ? LV_SYMBOL_BELL : LV_SYMBOL_MUTE);
    text_color(sound, t->prefs.bell ? theme->accent : MUTED);
    for(int i = 0; i < PHASES; i++) {
        bool active = i == t->phase;
        background(mode[i], active ? theme->selected : theme->panel);
        lv_obj_set_style_border_color(mode[i], lv_color_hex(theme->accent), 0);
        lv_obj_set_style_border_width(mode[i], active ? 2 : 0, 0);
        text_color(mode_name[i], active ? theme->accent : WHITE);
        text_color(length[i], active ? theme->accent : MUTED);
        int minutes = active && (running || paused) ? (int)(t->duration / 60000) : t->prefs.minutes[i];
        lv_label_set_text_fmt(length[i], "%d 分钟", minutes);
    }
    lv_label_set_text(symbol, running ? LV_SYMBOL_PAUSE : LV_SYMBOL_PLAY);
    lv_label_set_text_fmt(action, "%s%s", running ? "暂停" : paused ? "继续" : "开始", names[t->phase]);
    lv_label_set_text(hint_icon, running || paused ? LV_SYMBOL_KEYBOARD : LV_SYMBOL_LEFT " " LV_SYMBOL_RIGHT);
    lv_label_set_text(hint, running ? "回车暂停" : paused ? "回车继续" : "切换模式");
}

static void save_changes(void)
{
    if(!dirty) return;
    dirty = !save_preferences(&clock_state.prefs);
    if(dirty) message("设置未保存");
}

static bool advance(uint32_t now)
{
    pomodoro_day(&clock_state, today());
    bool focus = clock_state.phase == FOCUS;
    if(!pomodoro_tick(&clock_state, now)) return false;
    notice  = NULL;
    editing = false;
    save_changes();
    if(tone_page_visible()) tone_page_close();
    if(clock_state.prefs.bell) bell_play(chosen_tone());
    if(focus && !save_count(&clock_state)) message("轮数未保存");
    return true;
}

static void tick(lv_timer_t * timer)
{
    lv_timer_set_period(timer, tone_page_visible() ? 40 : 100);
    int day         = clock_state.day;
    unsigned before = (clock_state.remaining + 999) / 1000;
    bool changed    = advance(lv_tick_get()) || day != clock_state.day;
    if(notice && lv_tick_elaps(notice_start) > 2500) {
        notice  = NULL;
        changed = true;
    }
    if(tone_page_visible())
        tone_page_tick();
    else if(bell_failed()) {
        message("响铃失败");
        changed = true;
    }
    if(changed)
        render();
    else if(before != (clock_state.remaining + 999) / 1000)
        update_time();
}

static void set_bell(bool on)
{
    if(!on) bell_stop();
    clock_state.prefs.bell = on;
    dirty                  = true;
    message(on ? "响铃已开" : "响铃已关");
}

static void settings_input(lv_obj_t * obj, uint32_t key)
{
    if(obj == audition || (selected == BELL_ROW && (key == LV_KEY_ENTER || key == ' '))) {
        selected = BELL_ROW;
        if(tones_count())
            tone_page_open(tone_index(clock_state.prefs.tone));
        else {
            bell_play(NULL);
            message("内置提示音");
        }
        return;
    }
    if(obj == done || key == LV_KEY_ENTER || key == LV_KEY_ESC) {
        editing = false;
        save_changes();
        return;
    }
    if(key == LV_KEY_UP) selected = (selected + SETTINGS_ROWS - 1) % SETTINGS_ROWS;
    if(key == LV_KEY_DOWN) selected = (selected + 1) % SETTINGS_ROWS;
    int delta = (key == LV_KEY_RIGHT) - (key == LV_KEY_LEFT);
    for(int i = 0; i < BELL_ROW; i++) {
        if(obj == minus[i] || obj == plus[i]) {
            selected = i;
            delta    = obj == plus[i] ? 1 : -1;
        }
    }
    if(obj == lv_obj_get_parent(bell_switch)) {
        selected = BELL_ROW;
        set_bell(!clock_state.prefs.bell);
    } else if(delta && selected == BELL_ROW) {
        set_bell(delta > 0);
        if(delta > 0) bell_play(chosen_tone());
    } else if(delta) {
        bool interval = selected == INTERVAL_ROW;
        int * number  = interval ? &clock_state.prefs.rounds : &clock_state.prefs.minutes[selected];
        int limit     = interval ? MAX_ROUNDS : MAX_MINUTES;
        if(*number + delta < 1 || *number + delta > limit) return;
        *number += delta;
        dirty = true;
        if(interval) return;
        if(clock_state.state == READY)
            pomodoro_select(&clock_state, clock_state.phase);
        else
            message("下次生效");
    }
}

static void home_input(lv_obj_t * obj, uint32_t key, uint32_t now)
{
    pomodoro_t * t = &clock_state;
    if(key == LV_KEY_ESC) {
        in_back = true;
        lv_indev_set_group(pgs_get_keyboard(), back);
        pgs_backlist_hidden(false, false);
    } else if(obj == gear || key == LV_KEY_UP) {
        selected = t->phase;
        editing  = true;
    } else if(obj == lv_obj_get_parent(sound)) {
        set_bell(!t->prefs.bell);
        save_changes();
    } else if(obj == primary || key == LV_KEY_ENTER) {
        bell_stop();
        pomodoro_toggle(t, now);
    } else if(obj == reset || key == LV_KEY_DOWN) {
        bell_stop();
        pomodoro_select(t, t->phase);
    } else {
        int phase = -1;
        if(key == LV_KEY_LEFT) phase = (t->phase + PHASES - 1) % PHASES;
        if(key == LV_KEY_RIGHT) phase = (t->phase + 1) % PHASES;
        for(int i = 0; i < PHASES; i++) {
            if(obj == mode[i]) phase = i;
        }
        if(phase < 0) return;
        if(t->state == RUNNING || t->state == PAUSED)
            message("请先重置");
        else {
            bell_stop();
            pomodoro_select(t, phase);
        }
    }
}

static void input(lv_event_t * event)
{
    if(in_back) return;
    uint32_t now = lv_tick_get();
    /* A press on the last frame must not start the next session by accident. */
    if(!advance(now)) {
        lv_obj_t * obj = lv_event_get_current_target(event);
        uint32_t key   = lv_event_get_code(event) == LV_EVENT_KEY ? lv_event_get_key(event) : 0;
        notice         = NULL;
        if(tone_page_visible()) {
            const tone_t * choice = tone_page_input(obj, key);
            if(tone_page_visible()) return;
            if(choice) {
                strcpy(clock_state.prefs.tone, choice->file);
                dirty = true;
                message(clock_state.prefs.bell ? "铃声已选" : "已选 · 静音");
                save_changes();
            }
        } else if(editing)
            settings_input(obj, key);
        else
            home_input(obj, key, now);
    }
    render();
}

static void close_back(uint32_t key)
{
    if(key == LV_KEY_ESC) {
        in_back = false;
        lv_indev_set_group(pgs_get_keyboard(), keys);
    }
}

static void scan_tones(void * unused)
{
    (void)unused;
    tones_scan();
}

int main(void)
{
    pgs_startup_begin("pomodoro");
    pgs_startup_prepare(scan_tones, NULL);
    load_preferences(&clock_state);
    pomodoro_select(&clock_state, FOCUS);
    lv_obj_t * screen = lv_screen_active();
    background(screen, INK);
    lv_obj_remove_flag(screen, LV_OBJ_FLAG_SCROLLABLE);
    keys = lv_group_create();
    lv_group_add_obj(keys, screen);
    lv_obj_add_event_cb(screen, input, LV_EVENT_KEY, NULL);
    build_dial(screen);
    build_home(screen);
    build_settings(screen);
    tone_page_init(screen);
    render();
    back = lv_group_create();
    pgs_backlist_init(lv_layer_top(), back, close_back);
    pgs_backlist_hidden(true, true);
    pgs_startup_ready(keys, PGS_TRANSITION_MS);
    lv_timer_create(tick, 100, NULL);
    while(1) usleep(1000 * lv_timer_handler());
}
