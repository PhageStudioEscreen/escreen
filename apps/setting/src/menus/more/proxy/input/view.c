#include "menus/more/proxy/view.h"

#include <stdio.h>
#include <string.h>

/* No pointer into a text area survives leaving the editor. Keyboard events
 * and the on-screen keys share exactly the same editing path. */
static bool rejected;

static void hint(const char * error)
{
    const char * text = lv_textarea_get_text(setting_ui.text_input);
    bool host         = setting_ui.model.proxy.focus == PROXY_HOST;
    size_t n          = strlen(text);
    if(!error && n > (host ? 253u : 5u)) error = host ? "地址最多 253 个字符" : "端口范围为 1 到 65535";
    if(error)
        lv_label_set_text(setting_ui.status, error);
    else if(!host)
        lv_label_set_text(setting_ui.status, "范围 1 到 65535");
    else if(!strcmp(text, "127.0.0.1") || !strcmp(text, "localhost"))
        lv_label_set_text(setting_ui.status, "此地址指键盘本机，不是电脑");
    else
        lv_label_set_text_fmt(setting_ui.status, "仅填 IPv4 或域名  ·  %u / 253", (unsigned)n);
    lv_obj_set_style_text_color(setting_ui.status, lv_color_hex(error ? 0xff928f : MUTED), 0);
}

static void field_event(lv_event_t * e)
{
    if(lv_event_get_code(e) == LV_EVENT_PRESSED)
        setting_ui.replace_text = false;
    else {
        rejected = false;
        hint(NULL);
    }
}

bool proxy_input_key(uint32_t key)
{
    const settings_proxy_t * p = &setting_ui.model.proxy;
    if(p->panel != PROXY_INPUT || !setting_ui.text_input) return false;
    if(key == LV_KEY_ESC) return false;
    if(key == LV_KEY_BACKSPACE || key == LV_KEY_DEL) {
        rejected = false;
        hint(NULL);
    }
    if(key > 127 || (key >= ' ' && key <= 126 && p->focus == PROXY_PORT && (key < '0' || key > '9'))) {
        rejected = true;
        hint(p->focus == PROXY_PORT ? "端口只能输入数字" : "请使用英文域名或 IPv4 地址");
        return true;
    }
    if(rejected) {
        hint("输入无效，请删除或清空后重试");
        return true;
    }
    return ui_radio_text_key(key, false);
}

bool proxy_input_action(settings_key_t key)
{
    if(setting_ui.model.proxy.panel != PROXY_INPUT || key == NAV_BACK) return false;
    if(key == NAV_ENTER && setting_ui.text_input) {
        const char * error = rejected ? "输入无效，请删除或清空后重试"
                                      : proxy_submit(&setting_ui.model, lv_textarea_get_text(setting_ui.text_input));
        if(error)
            hint(error);
        else {
            setting_ui.model.data.feedback = FEEDBACK_KEY;
            setting_ui.dirty               = true;
        }
    }
    return true;
}

static void tap(lv_event_t * event)
{
    if(setting_ui.dirty || !setting_ui.text_input) return;
    int key = (int)(intptr_t)lv_event_get_user_data(event);
    if(key)
        proxy_input_key(key);
    else {
        setting_ui.replace_text = false;
        lv_textarea_set_text(setting_ui.text_input, "");
        rejected = false;
        hint(NULL);
    }
}

static void keycap(int x, int y, int w, int h, int key)
{
    char label[2]  = {(char)key, 0};
    lv_obj_t * cap = ui_box(setting_ui.body, x, y, w, h, 7, key >= '0' && key <= '9' ? 0x252731 : 0x1b1c23);
    ui_clickable(cap, tap, key);
    ui_center(cap,
              !key                      ? "清空"
              : key == LV_KEY_BACKSPACE ? "删除"
                                        : label,
              base_font_16, key ? WHITE : CONNECTED, 0, 0);
}

void proxy_input_show(void)
{
    const settings_proxy_t * p = &setting_ui.model.proxy;
    bool host                  = p->focus == PROXY_HOST;
    lv_label_set_text(setting_ui.title, host ? "网络代理  /  服务器地址" : "网络代理  /  端口");
    ui_footer(true, false);
    lv_label_set_text(setting_ui.hint_back, "取消");
    lv_label_set_text(setting_ui.hint_enter, "确定");
    lv_obj_t * box = ui_box(setting_ui.body, 10, 0, 449, 36, 9, PANEL);
    ui_radio_focus(box, 9);
    lv_obj_t * edit       = ui_radio_single_line_input(box, 429, 32, base_font_16);
    setting_ui.text_input = edit;
    lv_obj_center(edit);
    lv_obj_set_style_pad_top(edit, 6, 0);
    /* Keep a sentinel character to reject overlength input instead of
     * accepting a truncated address/port. */
    lv_textarea_set_max_length(edit, host ? 254 : 6);
    lv_textarea_set_placeholder_text(edit, host ? "输入地址，不含协议和端口" : "输入端口号");
    lv_obj_set_style_text_color(edit, lv_color_hex(MUTED), LV_PART_TEXTAREA_PLACEHOLDER);
    char number[12] = {0};
    if(p->draft.port) snprintf(number, sizeof(number), "%u", p->draft.port);
    lv_textarea_set_text(edit, host ? p->draft.host : number);
    setting_ui.replace_text = true;
    rejected                = false;
    lv_obj_add_event_cb(edit, field_event, LV_EVENT_PRESSED, NULL);
    lv_obj_add_event_cb(edit, field_event, LV_EVENT_VALUE_CHANGED, NULL);
    keycap(465, 0, 61, 36, 0);
    if(host) {
        const char * rows[] = {"1234567890", "qwertyuiop", "asdfghjkl-", "zxcvbnm."};
        for(int i = 0; i < 4; i++)
            for(int j = 0; rows[i][j]; j++) keycap(10 + j * 52, 41 + i * 33, 48, 30, rows[i][j]);
        keycap(426, 140, 100, 30, LV_KEY_BACKSPACE);
    } else {
        for(int i = 0; i < 10; i++) keycap(10 + i % 5 * 104, 44 + i / 5 * 46, 100, 41, "1234567890"[i]);
        ui_center(setting_ui.body, "请输入代理服务器提供的端口号", base_font_14, MUTED, 0, 64);
    }
    hint(NULL);
}
