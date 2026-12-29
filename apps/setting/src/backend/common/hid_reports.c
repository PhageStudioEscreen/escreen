#include "uart_hid.h"
#include "pgs_escreen_reports.h"

/* Parse HID short items, including padding, per-ID bit counts and nested
 * collections. A malformed descriptor means unknown, never eight "no"s. */
typedef struct
{
    uint32_t page, size, count;
    uint8_t id;
} hid_globals_t;

enum { MAX_BITS = 4096 * 8 };

bool uart_hid_reports(keyboard_reports_t * reports, const uint8_t * data, size_t len)
{
    *reports = (keyboard_reports_t){0};
    if(!data || !len || len > 4096) return false;
    keyboard_reports_t out = {0};
    hid_globals_t g        = {0}, stack[8];
    uint32_t usage         = 0;
    struct
    {
        uint32_t usage;
        unsigned collection;
    } app          = {0}, parents[16];
    unsigned depth = 0, sp = 0, monitor_bits = 0;
    uint16_t bits[KBD_DIRECTIONS][256] = {0};
    unsigned via[KBD_DIRECTIONS] = {0}, screen[KBD_DIRECTIONS] = {0};
    bool exact[KBD_DIRECTIONS] = {0};
    for(size_t i = 0; i < len;) {
        uint8_t tag = data[i++];
        unsigned n  = tag & 3;
        if(n == 3) n = 4;
        if(tag == 0xfe || n > len - i) return false;
        uint32_t value = 0;
        for(unsigned j = 0; j < n; j++) value |= (uint32_t)data[i++] << (8 * j);
        switch(tag & 0xfc) {
            case 0x04:
                if(value > UINT16_MAX) return false;
                g.page = value;
                break;
            case 0x74: g.size = value; break;
            case 0x94: g.count = value; break;
            case 0x84:
                if(!value || value > 255) return false;
                g.id = value;
                break;
            case 0xa4:
                if(sp == sizeof(stack) / sizeof(stack[0])) return false;
                stack[sp++] = g;
                break;
            case 0xb4:
                if(!sp) return false;
                g = stack[--sp];
                break;
            case 0x08: /* Usage */
            case 0x18: /* Usage minimum */
                if(!usage) usage = n == 4 ? value : (g.page << 16) | value;
                break;
            case 0xa0:
                if(depth == sizeof(parents) / sizeof(parents[0])) return false;
                parents[depth++] = app;
                if(value == 1) {
                    app.usage = usage;
                    /* The offset uniquely identifies even nested applications
                     * with the same usage. Physical collections inherit it. */
                    app.collection = (unsigned)i;
                }
                break;
            case 0xc0:
                if(!depth) return false;
                app = parents[--depth];
                break;
            case 0x80:   /* Input */
            case 0x90: { /* Output */
                int dir          = (tag & 0xfc) == 0x80 ? KBD_RX : KBD_TX;
                uint16_t * total = &bits[dir][g.id];
                if(!depth || !g.size || !g.count || g.count > (MAX_BITS - *total) / g.size) return false;
                bool first = !*total;
                *total += g.count * g.size;
                if(value & 1) break; /* Constant fields still occupy wire space. */
                if(dir == KBD_RX) {
                    if(app.usage == 0x10006 && g.page == 7) {
                        if(!(value & 2)) out.supported[KBD_STANDARD] = true;
                        if((value & 2) && g.size == 1 && g.count >= 32) out.supported[KBD_NKRO] = true;
                    }
                    if(app.usage == 0x10002) out.supported[KBD_MOUSE] = true;
                    if(app.usage == 0x10080) out.supported[KBD_SYSTEM] = true;
                    if(app.usage == 0xc0001) out.supported[KBD_MEDIA] = true;
                    if(app.usage == 0x10004 || app.usage == 0x10005) out.supported[KBD_GAMEPAD] = true;
                }
                /* The fixed-size command starts immediately after the ID.
                 * Padding or another field before it would change the wire layout. */
                if(!first || !(value & 2) || g.size != 8) break;
                if(dir == KBD_RX && app.usage == 0xffb000b1 && usage == 0xffb000b2 &&
                   g.id == ESCREEN_REPORT_ID_MONITOR_INPUT && (g.count == 7 || g.count == 8))
                    monitor_bits = g.count * 8;
                if(app.usage == 0xff600061 && usage == (dir == KBD_RX ? 0xff600062 : 0xff600063) &&
                   g.id == (dir == KBD_RX ? VIA_IN : VIA_OUT))
                    via[dir] = app.collection;
                if(app.usage == 0xffa000a1 && usage == (dir == KBD_RX ? 0xffa000a2 : 0xffa000a3) &&
                   g.id == (dir == KBD_RX ? ESCREEN_IN : ESCREEN_OUT) && g.count >= (dir == KBD_RX ? 3u : 1u)) {
                    screen[dir] = app.collection;
                    exact[dir]  = g.count == (dir == KBD_RX ? 32u : 22u) && value == 2;
                }
                break;
            }
        }
        if(!(tag & 0x0c)) usage = 0; /* Local items expire after every main item. */
    }
    if(sp || depth) return false;
    for(int dir = 0; dir < KBD_DIRECTIONS; dir++) {
        for(unsigned id = 0; id < 256; id++) {
            if(!bits[dir][id]) continue;
            if(id && bits[dir][0]) return false;
            unsigned bytes = (bits[dir][id] + 7) / 8 + (id != 0);
            if(bytes > out.bytes[dir]) out.bytes[dir] = bytes;
            out.numbered[dir] = id != 0;
        }
    }
    if(!out.bytes[KBD_RX]) return false;
    out.supported[KBD_VIA]     = via[KBD_RX] && via[KBD_RX] == via[KBD_TX];
    out.supported[KBD_ESCREEN] = screen[KBD_RX] && screen[KBD_RX] == screen[KBD_TX];
    out.query_v1 = out.supported[KBD_ESCREEN] && exact[KBD_RX] && exact[KBD_TX] && bits[KBD_RX][ESCREEN_IN] == 32 * 8 &&
                   bits[KBD_TX][ESCREEN_OUT] == 22 * 8;
    out.monitor_input = monitor_bits && bits[KBD_RX][ESCREEN_REPORT_ID_MONITOR_INPUT] == monitor_bits;
    out.known         = true;
    *reports          = out;
    return true;
}
