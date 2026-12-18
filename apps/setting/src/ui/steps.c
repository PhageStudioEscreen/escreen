#include "ui/radio.h"

static struct
{
    unsigned count;
    lv_obj_t *spinner, *message, *number, *note;
    lv_obj_t *labels[RADIO_MAX_STEPS], *fills[RADIO_MAX_STEPS];
} progress;

static void progress_width(void * obj, int32_t width)
{
    lv_obj_set_width(obj, width);
}

static void animate_fill(lv_obj_t * fill, int start, int width, uint32_t duration)
{
    lv_anim_t a;
    lv_anim_init(&a);
    lv_anim_set_var(&a, fill);
    lv_anim_set_exec_cb(&a, progress_width);
    lv_anim_set_values(&a, start, width);
    lv_anim_set_duration(&a, duration);
    lv_anim_start(&a);
}

/* The panel and its spinner live across all stages. An optional note
 * describes the current action without replacing the panel. */
bool ui_steps_update(unsigned step, uint32_t elapsed, uint32_t duration, const char * message, const char * note)
{
    unsigned count = progress.count;
    if(!progress.spinner || step > count) return false;
    bool multi = count > 1;
    bool done  = step == count;
    lv_label_set_text(setting_ui.hint_back, done ? "返回" : "取消");
    lv_label_set_text(progress.message, message);
    lv_label_set_text(progress.note, note ? note : "");
    if(done) {
        lv_obj_delete(progress.spinner);
        ui_text_at(lv_obj_get_parent(progress.message), LV_SYMBOL_OK, &lv_font_montserrat_18, CONNECTED,
                   LV_ALIGN_LEFT_MID, 22, multi ? -30 : -20);
    }
    if(multi) {
        lv_label_set_text_fmt(progress.number, "%u / %u", done ? count : step + 1, count);
    }

    /* The model clock can advance past a segment before LVGL draws its
     * final frame. Finish it explicitly, including any skipped steps. */
    for(unsigned i = 0; i < step; i++) {
        lv_obj_t * fill = progress.fills[i];
        lv_anim_delete(fill, progress_width);
        int current = lv_obj_get_style_width(fill, 0);
        int width   = lv_obj_get_style_width(lv_obj_get_parent(fill), 0);
        /* A probe may finish well before its deadline. Ease the last
         * segment to full rather than jumping most of the track at once. */
        if(done && i + 1 == count && current > 0 && current < width - 2)
            animate_fill(fill, current, width, 180);
        else
            lv_obj_set_width(fill, lv_pct(100));
        if(multi) lv_obj_set_style_text_color(progress.labels[i], lv_color_hex(MUTED), 0);
    }
    if(done) return true;
    if(multi) lv_obj_set_style_text_color(progress.labels[step], lv_color_hex(WHITE), 0);
    lv_obj_t * fill = progress.fills[step];
    int width       = lv_obj_get_style_width(lv_obj_get_parent(fill), 0);
    if(duration <= elapsed) return true; /* Unknown duration: show only the spinner. */
    animate_fill(fill, 1 + (width - 1) * elapsed / duration, width, duration - elapsed);
    return true;
}

void ui_steps_create(const char * const * labels, unsigned count)
{
    if(!count || count > RADIO_MAX_STEPS) return;
    progress.count   = count;
    bool multi       = count > 1;
    lv_obj_t * panel = ui_box(setting_ui.body, 122, 0, 402, BODY_H, 11, PANEL);
    int y            = multi ? -30 : -20;
    progress.spinner = ui_radio_spinner_create(panel, 20);
    lv_obj_null_on_delete(&progress.spinner);
    lv_obj_align(progress.spinner, LV_ALIGN_LEFT_MID, 21, y);
    progress.message = ui_text_at(panel, "", base_font_20, WHITE, LV_ALIGN_LEFT_MID, 55, y);
    progress.note    = ui_text_at(panel, "", base_font_14, MUTED, LV_ALIGN_LEFT_MID, 55, multi ? -7 : 7);
    /* A phase can last less than a second. Keep the action visible rather
     * than scrolling it away for a long name, and leave room for the count. */
    lv_obj_set_size(progress.message, 270, lv_font_get_line_height(base_font_20));
    lv_label_set_long_mode(progress.message, LV_LABEL_LONG_DOT);
    if(multi) progress.number = ui_text_at(panel, "", base_font_14, MUTED, LV_ALIGN_RIGHT_MID, -21, y);

    /* Each segment spans its part of one continuous blue-to-rose gradient.
     * Only the current fill animates; no per-frame widget reconstruction. */
    for(unsigned i = 0; i < count; i++) {
        int x            = 18 + 366 * i / count;
        int width        = 18 + 366 * (i + 1) / count - x - 6;
        lv_obj_t * track = ui_box(panel, x + 3, multi ? 95 : 109, width, 5, 3, 0x383842);
        if(multi) {
            lv_obj_t * slot    = ui_box(panel, x, 107, width + 6, 28, 0, NO_FILL);
            const char * label = labels[i];
            progress.labels[i] = ui_center(slot, label, base_font_14, MUTED, 0, 0);
        }
        lv_obj_t * fill   = ui_box(track, 0, 0, 0, 5, 3, AZURE);
        progress.fills[i] = fill;
        lv_color_t start = lv_color_hex(AZURE), end = lv_color_hex(ROSE);
        lv_obj_set_style_bg_color(fill, lv_color_mix(end, start, i * 255 / count), 0);
        lv_obj_set_style_bg_grad_color(fill, lv_color_mix(end, start, (i + 1) * 255 / count), 0);
        lv_obj_set_style_bg_grad_dir(fill, LV_GRAD_DIR_HOR, 0);
    }
}
