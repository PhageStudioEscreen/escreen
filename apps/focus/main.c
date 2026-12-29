/* A small offline timer used for the build -> preview -> deploy walkthrough.
 * Deliberately not part of the factory image or the default publish set. */
#include <unistd.h>
#include "pgs_modules.h"
#include "pgs_utils.h"
#include "pgs_startup.h"
#include "pgs_transition.h"

#define CORAL 0xff8265
#define MINT 0x79e5bf
#define WHITE 0xf5f9fa
#define MUTED 0x9cb3b9

static lv_obj_t * ring;
static lv_obj_t * clock_text;
static lv_obj_t * phase;
static lv_obj_t * toggle;
static lv_obj_t * toggle_text;
static lv_obj_t * minus;
static lv_obj_t * plus;
static unsigned minutes = 25;
static uint32_t remaining = 25 * 60000;
static uint32_t started;
static bool running;

static lv_obj_t * label(lv_obj_t * parent, const char * text, const lv_font_t * font, unsigned color)
{
    lv_obj_t * obj = lv_label_create(parent);
    lv_obj_set_style_text_font(obj, font, 0);
    lv_obj_set_style_text_color(obj, lv_color_hex(color), 0);
    lv_label_set_text(obj, text);
    if(parent != lv_screen_active()) lv_obj_center(obj);
    return obj;
}

static uint32_t left(void)
{
    if(!running) return remaining;
    uint32_t elapsed = lv_tick_elaps(started);
    return elapsed >= remaining ? 0 : remaining - elapsed;
}

static void update(lv_timer_t * timer)
{
    (void)timer;
    uint32_t ms = left();
    if(!ms) {
        remaining = 0;
        running = false;
    }
    unsigned seconds = (ms + 999) / 1000;
    lv_label_set_text_fmt(clock_text, "%02u:%02u", seconds / 60, seconds % 60);
    lv_arc_set_value(ring, (int)(ms / (minutes * 60)));
    lv_label_set_text(phase, !ms ? "已完成" : running ? "专注中" :
                      ms == minutes * 60000 ? "准备专注" : "已暂停");
    lv_obj_align_to(clock_text, ring, LV_ALIGN_CENTER, 0, -10);
    lv_obj_align_to(phase, ring, LV_ALIGN_CENTER, 0, 33);
    lv_label_set_text(toggle_text, !ms ? "再来一轮" : running ? "暂停" :
                      ms == minutes * 60000 ? "开始" : "继续");
    lv_obj_set_style_bg_color(toggle, lv_color_hex(running ? CORAL : MINT), 0);
    lv_obj_set_state(minus, LV_STATE_DISABLED, running || minutes <= 5);
    lv_obj_set_state(plus, LV_STATE_DISABLED, running || minutes >= 60);
}

static void adjust(int delta)
{
    if(running || (delta < 0 && minutes <= 5) || (delta > 0 && minutes >= 60)) return;
    minutes += delta;
    remaining = minutes * 60000;
    update(NULL);
}

static void handle(lv_event_t * event)
{
    lv_obj_t * obj = lv_event_get_target(event);
    if(lv_event_get_code(event) == LV_EVENT_KEY) {
        switch(lv_event_get_key(event)) {
            case LV_KEY_LEFT: adjust(-5); break;
            case LV_KEY_RIGHT: adjust(5); break;
            case LV_KEY_ESC:
                pgs_transition_fade_out(PGS_TRANSITION_MS);
                pgs_cleanup();
                break;
            default: break;
        }
        return;
    }
    if(obj == minus || obj == plus) {
        adjust(obj == minus ? -5 : 5);
        return;
    }
    if(running) remaining = left();
    else {
        if(!remaining) remaining = minutes * 60000;
        started = lv_tick_get();
    }
    running = !running;
    update(NULL);
}

static lv_obj_t * button(lv_obj_t * parent, int x, int y, int width, const char * text)
{
    lv_obj_t * obj = lv_button_create(parent);
    lv_obj_remove_style_all(obj);
    lv_obj_set_pos(obj, x, y);
    lv_obj_set_size(obj, width, 46);
    lv_obj_set_style_radius(obj, 14, 0);
    lv_obj_set_style_bg_color(obj, lv_color_hex(0x234049), 0);
    lv_obj_set_style_bg_opa(obj, LV_OPA_COVER, 0);
    lv_obj_set_style_opa(obj, LV_OPA_40, LV_STATE_DISABLED);
    lv_obj_set_style_opa(obj, LV_OPA_70, LV_STATE_PRESSED);
    lv_obj_add_event_cb(obj, handle, LV_EVENT_CLICKED, NULL);
    if(text) label(obj, text, &lv_font_montserrat_18, WHITE);
    return obj;
}

int main(void)
{
    pgs_startup_begin("focus");
    lv_obj_t * screen = lv_screen_active();
    lv_obj_set_style_bg_color(screen, lv_color_hex(0x10272f), 0);
    ring = lv_arc_create(screen);
    lv_obj_set_pos(ring, 18, 16);
    lv_obj_set_size(ring, 208, 208);
    lv_obj_remove_style(ring, NULL, LV_PART_KNOB);
    lv_obj_remove_flag(ring, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_set_style_arc_color(ring, lv_color_hex(0x29444b), LV_PART_MAIN);
    lv_obj_set_style_arc_color(ring, lv_color_hex(CORAL), LV_PART_INDICATOR);
    lv_obj_set_style_arc_width(ring, 9, LV_PART_MAIN);
    lv_obj_set_style_arc_width(ring, 9, LV_PART_INDICATOR);
    lv_arc_set_rotation(ring, 270);
    lv_arc_set_bg_angles(ring, 0, 360);
    lv_arc_set_range(ring, 0, 1000);
    clock_text = label(screen, "25:00", &lv_font_montserrat_48, WHITE);
    phase = label(screen, "准备专注", base_font_16, MUTED);
    lv_obj_set_pos(label(screen, "专注时钟", base_font_24, WHITE), 250, 28);
    lv_obj_set_pos(label(screen, "FOCUS", &lv_font_montserrat_14, MINT), 445, 38);
    lv_obj_set_pos(label(screen, "暂停时可调整时长", base_font_16, MUTED), 250, 69);
    minus = button(screen, 250, 111, 66, "-5");
    toggle = button(screen, 326, 111, 106, NULL);
    toggle_text = label(toggle, "开始", base_font_20, 0x10272f);
    plus = button(screen, 442, 111, 66, "+5");
    lv_obj_set_pos(label(screen, "左右调整    回车确认    Esc 返回", base_font_16, MUTED), 250, 185);
    lv_group_t * group = lv_group_create();
    lv_group_add_obj(group, toggle);
    lv_obj_add_event_cb(toggle, handle, LV_EVENT_KEY, NULL);
    update(NULL);
    lv_timer_create(update, 250, NULL);
    pgs_startup_ready(group, 180);
    while(1) usleep(1000 * lv_timer_handler());
}
