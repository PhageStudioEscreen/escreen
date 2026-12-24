#include "settings_model.h"

#include <inttypes.h>
#include <stdio.h>
#include <string.h>

const char * const keyboard_feature_names[KBD_CAPS] = {"标准键盘", "NKRO 全键无冲", "鼠标",     "多媒体控制",
                                                       "系统控制", "游戏手柄",      "VIA 接口", "EScreen 接口"};

static const char * const labels[KEYBOARD_PAGES][TILE_COUNT] = {
    [KEYBOARD_DEVICE] = {"设备名称", "VID / PID", "设备版本", "EScreen 协议版本"},
    [KEYBOARD_LINK]   = {"通信接口", "串口波特率", "HID 协议版本", "最大报告长度（收/发）"},
    [KEYBOARD_STATS]  = {"通信错误", "通信超时", "重新枚举", "理论载荷速率（收/发）"},
};

static const char * summary(const settings_model_t * m, char scratch[SETTINGS_SUMMARY_SIZE])
{
    (void)m;
    (void)scratch;
    return "UART-HID";
}

/* 8N1: ten line bits per byte. IREP = magic + length; OREP adds the
 * two-byte register. The report ID travels on the wire but isn't payload. */
uint32_t keyboard_payload_bytes_per_second(const keyboard_info_t * info, int dir)
{
    if(info->state != KBD_ENUMERATED || !info->reports.known || dir < 0 || dir >= KBD_DIRECTIONS) return 0;
    unsigned bytes = info->reports.bytes[dir], id = info->reports.numbered[dir];
    if(bytes <= id) return 0;
    unsigned line_bits = 10 * (bytes + (dir == KBD_RX ? 6 : 8));
    return ((uint64_t)info->baudrate * (bytes - id) + line_bits / 2) / line_bits;
}

static void rates(char text[64], const keyboard_info_t * info)
{
    char speed[KBD_DIRECTIONS][16] = {"--", "--"};
    bool known                     = false;
    for(int d = 0; d < KBD_DIRECTIONS; d++) {
        uint32_t bps = keyboard_payload_bytes_per_second(info, d);
        if(!bps) continue;
        known               = true;
        uint32_t hundredths = (bps + 5) / 10;
        snprintf(speed[d], sizeof(speed[d]), "%u.%02u", hundredths / 100, hundredths % 100);
    }
    if(known) snprintf(text, 64, "%s / %s kB/s", speed[KBD_RX], speed[KBD_TX]);
}

static void format_page(settings_keyboard_t * k)
{
    const keyboard_info_t * info = &k->info;
    bool present                 = info->state == KBD_ENUMERATED;
    char(*v)[64]                 = k->values;
    for(int i = 0; i < TILE_COUNT; i++) strcpy(v[i], "--");
    if(k->page == KEYBOARD_DEVICE && present) {
        /* The longer device name is borrowed directly in item(). */
        snprintf(v[1], 64, "0x%04X / 0x%04X", info->vendor, info->product);
        if(info->has_version) snprintf(v[2], 64, "0x%04X", info->version);
        if(info->has_escreen_version) snprintf(v[3], 64, "0x%04X", info->escreen_version);
    } else if(k->page == KEYBOARD_LINK) {
        if(*info->port) snprintf(v[0], 64, "%s%s%s", info->uart, *info->uart ? "  ·  " : "", info->port);
        if(info->baudrate) snprintf(v[1], 64, "%u baud", info->baudrate);
        if(present && info->hid_version) snprintf(v[2], 64, "%X.%02X", info->hid_version >> 8, info->hid_version & 255);
        if(present && info->reports.bytes[KBD_RX])
            snprintf(v[3], 64, "%u B / %u B", info->reports.bytes[KBD_RX], info->reports.bytes[KBD_TX]);
    } else if(k->page == KEYBOARD_STATS && present) {
        for(int i = 0; i < KBD_COUNTERS; i++)
            if(info->count_valid[i]) snprintf(v[i], 64, "%" PRIu64 " 次", info->counts[i]);
        rates(v[3], info);
    }
}

static settings_item_t item(const settings_model_t * m, int row)
{
    const settings_keyboard_t * k = &m->keyboard;
    const keyboard_info_t * info  = &k->info;
    const char * text             = k->values[row];
    const char * label            = labels[k->page][row];
    if(k->page == KEYBOARD_DEVICE && !row && info->state == KBD_ENUMERATED && *info->name) text = info->name;
    if(k->page == KEYBOARD_LINK && row == 1 && info->state != KBD_ENUMERATED) label = "配置波特率";
    if(k->page == KEYBOARD_FEATURES) {
        label = keyboard_feature_names[row * 2];
        if(info->reports.known) text = info->reports.supported[row * 2] ? "支持" : "不支持";
    }
    static const setting_id_t keys[KEYBOARD_PAGES][TILE_COUNT] = {
        [KEYBOARD_DEVICE] = {KEY_KEYBOARD_NAME, KEY_KEYBOARD_IDS, KEY_KEYBOARD_VERSION},
        [KEYBOARD_LINK]   = {[1] = KEY_KEYBOARD_BAUD},
    };
    return (settings_item_t){.key = keys[k->page][row], .label = label, .kind = ITEM_INFO, .options = {text}};
}

/* Structure padding is not part of a reading. Do not interrupt a swipe or
 * restart a scrolling label if only padding changed between two polls. */
static bool same_reading(const keyboard_info_t * a, const keyboard_info_t * b)
{
    return a->state == b->state && a->baudrate == b->baudrate && a->vendor == b->vendor && a->product == b->product &&
           a->version == b->version && a->has_version == b->has_version && a->hid_version == b->hid_version &&
           a->escreen_version == b->escreen_version && a->has_escreen_version == b->has_escreen_version &&
           a->simulated == b->simulated && !strcmp(a->name, b->name) && !strcmp(a->port, b->port) &&
           !strcmp(a->hidraw, b->hidraw) && !strcmp(a->uart, b->uart) && !strcmp(a->instance, b->instance) &&
           a->reports.known == b->reports.known &&
           !memcmp(a->reports.bytes, b->reports.bytes, sizeof(a->reports.bytes)) &&
           !memcmp(a->reports.numbered, b->reports.numbered, sizeof(a->reports.numbered)) &&
           !memcmp(a->reports.supported, b->reports.supported, sizeof(a->reports.supported)) &&
           !memcmp(a->counts, b->counts, sizeof(a->counts)) &&
           !memcmp(a->count_valid, b->count_valid, sizeof(a->count_valid));
}

static bool refresh(settings_model_t * m)
{
    settings_keyboard_t * k = &m->keyboard;
    k->elapsed_ms           = 0;
    keyboard_info_t next    = {0};
    if(m->backend->stage)
        next = m->data.keyboard_info;
    else if(m->backend->read_keyboard)
        m->backend->read_keyboard(&next);
    if(same_reading(&next, &k->info)) return false;
    k->info = next;
    format_page(k);
    return true;
}

static void enter(settings_model_t * m)
{
    if(m->backend->stage) m->data.request_keyboard = true;
    m->keyboard.page = KEYBOARD_DEVICE;
    if(!refresh(m)) format_page(&m->keyboard);
}

static bool select_item(settings_model_t * m, int id)
{
    if(id < KEYBOARD_TAB_BASE || id >= KEYBOARD_TAB_BASE + KEYBOARD_PAGES) return false;
    m->keyboard.page = id - KEYBOARD_TAB_BASE;
    format_page(&m->keyboard);
    return true;
}

static bool input(settings_model_t * m, settings_key_t key)
{
    if(key == NAV_LEFT || key == NAV_RIGHT) {
        int page = settings_cycle(m->keyboard.page, KEYBOARD_PAGES, key == NAV_LEFT ? -1 : 1);
        select_item(m, KEYBOARD_TAB_BASE + page);
    } else if(key == NAV_SCAN || key == NAV_ENTER) {
        if(m->backend->stage) m->data.request_keyboard = true;
        refresh(m);
    }
    return key != NAV_BACK;
}

static bool tick(settings_model_t * m, uint32_t elapsed_ms)
{
    if(m->backend->stage) return m->data.keyboard_changed && refresh(m);
    if(elapsed_ms >= 1000 - m->keyboard.elapsed_ms) return refresh(m);
    m->keyboard.elapsed_ms += elapsed_ms;
    return false;
}

static const settings_controller_t controller = {
    .enter = enter, .select = select_item, .input = input, .tick = tick, .item = item};

static const settings_item_t details = {.kind = ITEM_LINK, .target = PAGE_KEYBOARD_DETAILS};

const settings_page_def_t keyboard_page = {
    .title     = "键盘",
    .icon      = "keyboard",
    .items     = {&details},
    .list_rows = 1,
    .summary   = summary,
};

const settings_page_def_t keyboard_details_page = {
    .title      = "详细信息",
    .controller = &controller,
};
