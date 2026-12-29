#include "backend/device/wlan.h"

#include <glib.h>
#include <string.h>

/* wpa_supplicant ctrl_iface encodes SSID bytes using printf_encode().
 * Never use the (possibly lossy) UTF-8 label to identify a network. */
static bool decode(wlan_ap_t * ap, const char * p)
{
    while(*p) {
        if(ap->length == sizeof(ap->raw)) return false;
        uint8_t byte = *p++;
        if(byte == '\\') {
            switch(*p++) {
                case 'x':
                    if(!g_ascii_isxdigit(p[0]) || !g_ascii_isxdigit(p[1])) return false;
                    byte = 16 * g_ascii_xdigit_value(p[0]) + g_ascii_xdigit_value(p[1]);
                    p += 2;
                    break;
                case 'n': byte = '\n'; break;
                case 'r': byte = '\r'; break;
                case 't': byte = '\t'; break;
                case 'e': byte = 27; break;
                case '"': byte = '"'; break;
                case '\\': break;
                default: return false;
            }
        }
        ap->raw[ap->length++] = byte;
    }
    if(!ap->length) return false;
    const char * raw = (const char *)ap->raw;
    char * out       = ap->name;
    for(int i = 0; i < ap->length;) {
        gunichar c = g_utf8_get_char_validated(raw + i, ap->length - i);
        if(c == (gunichar)-1 || c == (gunichar)-2) {
            c = '?';
            i++;
        } else {
            i += g_utf8_skip[ap->raw[i]];
            if(!g_unichar_isprint(c) || g_unichar_type(c) == G_UNICODE_FORMAT) c = '?';
        }
        out += g_unichar_to_utf8(c, out);
    }
    *out = 0;
    return true;
}

static wlan_security_t security(const char * flags)
{
    if(!flags) return AP_UNKNOWN;
    if(strstr(flags, "EAP") || strstr(flags, "802.1X")) return AP_ENTERPRISE;
    if(strstr(flags, "OWE")) return AP_OWE;
    if(strstr(flags, "SAE")) return strstr(flags, "PSK") ? AP_MIXED : AP_SAE;
    if(strstr(flags, "WPA2-PSK") || strstr(flags, "RSN-PSK")) return AP_WPA2;
    if(strstr(flags, "WPA-PSK")) return AP_WPA;
    if(strstr(flags, "WEP")) return AP_WEP;
    if(!strcmp(flags, "[ESS]") || !strcmp(flags, "[WPS][ESS]")) return AP_OPEN;
    return AP_UNKNOWN;
}

bool wlan_parse_ap(wlan_ap_t * ap, const char * ssid, const char * flags, int frequency, int level)
{
    *ap = (wlan_ap_t){.security  = security(flags),
                      .frequency = frequency > 0 ? (unsigned)frequency : 0,
                      .dbm       = level < 0 && level >= -127 ? level : 0};
    return ssid && decode(ap, ssid);
}

bool wlan_same(const wlan_ap_t * a, const wlan_ap_t * b)
{
    return a->length == b->length && !memcmp(a->raw, b->raw, a->length) && a->security == b->security;
}

static bool stronger(const wlan_ap_t * a, const wlan_ap_t * b)
{
    if(a->dbm != b->dbm) return a->dbm && (!b->dbm || a->dbm > b->dbm);
    int order = memcmp(a->raw, b->raw, MIN(a->length, b->length));
    if(order) return order < 0;
    if(a->length != b->length) return a->length < b->length;
    return a->security < b->security;
}

void wlan_insert(wlan_results_t * r, const wlan_ap_t * ap)
{
    int at = 0;
    while(at < r->count && !wlan_same(ap, &r->ap[at])) at++;
    if(at < r->count) {
        if(!stronger(ap, &r->ap[at])) return;
    } else if(r->count == WIFI_CAPACITY) {
        r->truncated = true;
        if(!stronger(ap, &r->ap[--at])) return;
    } else
        r->count++;
    while(at && stronger(ap, &r->ap[at - 1])) {
        r->ap[at] = r->ap[at - 1];
        at--;
    }
    r->ap[at] = *ap;
}

settings_network_t wlan_network(const wlan_ap_t * ap)
{
    static const char * const labels[] = {"未知", "开放网络",    "WEP",      "WPA", "WPA2",
                                          "WPA3", "WPA2 / WPA3", "企业认证", "OWE"};
    unsigned freq                      = ap->frequency;
    settings_network_t n               = {.ssid     = ap->name,
                                          .dbm      = ap->dbm,
                                          .security = labels[ap->security],
                                          .secure   = ap->security != AP_OPEN && ap->security != AP_UNKNOWN,
                                          .band     = ""};
    if(freq == 2484)
        n.channel = 14;
    else if(freq >= 2412 && freq <= 2472 && (freq - 2407) % 5 == 0)
        n.channel = (freq - 2407) / 5;
    if(n.channel)
        n.band = "2.4 GHz";
    else if(freq >= 5005 && freq <= 5895 && freq % 5 == 0) {
        n.band    = "5 GHz";
        n.channel = (freq - 5000) / 5;
    } else if(freq >= 5955 && freq <= 7115 && freq % 5 == 0) {
        n.band    = "6 GHz";
        n.channel = (freq - 5950) / 5;
    }
    return n;
}
