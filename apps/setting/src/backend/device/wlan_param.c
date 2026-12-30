#include "backend/device/wlan_link.h"

#include <fcntl.h>
#include <stdio.h>
#include <string.h>
#include <unistd.h>

/* RTL8723DU proc ABI. The second rate argument disables fallback. Mode
 * 1 in ps_info changes only LPS, never IPS or the driver's boot defaults. */
typedef struct
{
    const char * report;
    const char * command;
} option_t;

static const option_t rate[] = {
    [WIFI_RATE_AUTO] = {"RA\n", "ff 0\n"},
    [WIFI_RATE_24]   = {"FIXED OFDM_24M\n0x08 0\n", "08 0\n"},
    [WIFI_RATE_36]   = {"FIXED OFDM_36M\n0x09 0\n", "09 0\n"},
    [WIFI_RATE_54]   = {"FIXED OFDM_54M\n0x0b 0\n", "0b 0\n"},
};
static const option_t lps[] = {
    [WIFI_LPS_OFF] = {"NO LPS", "1 0\n"},
    [WIFI_LPS_MIN] = {"MIN", "1 1\n"},
    [WIFI_LPS_MAX] = {"MAX", "1 2\n"},
};

static const char * const nodes[WIFI_PARAMS] = {[WIFI_TX_RATE] = "rate_ctl", [WIFI_LPS] = "ps_info"};

static int open_node(const wlan_link_t * link, const char * node, int flags)
{
    if(!wlan_link_present(link)) return -1;
#ifdef PGS_WLAN_FIXTURE
    const char * root = g_getenv("PGS_WLAN_FIXTURE");
    if(!root) return -1;
#else
    const char * root = "/";
#endif
    g_autofree char * path = g_build_filename(root, "proc/net/rtl8723du", link->name, node, NULL);
    return open(path, flags | O_CLOEXEC | O_NOFOLLOW);
}

static bool read_node(const wlan_link_t * link, const char * node, char * data, size_t capacity)
{
    int fd = open_node(link, node, O_RDONLY);
    if(fd < 0) return false;
    size_t used = 0;
    while(used < capacity) {
        ssize_t n = read(fd, data + used, capacity - used);
        if(n < 0) {
            close(fd);
            return false;
        }
        if(!n) break;
        used += n;
    }
    close(fd);
    if(!used || used == capacity || data[used - 1] != '\n' || memchr(data, 0, used)) return false;
    data[used] = 0;
    return true;
}

/* RTL8723DU formats target as a signed integer or d.xx, including -0.xx.
 * Never parse NA, an index, or the adjustment columns as a power. */
static bool target_mbm(const char * text, int * mbm)
{
    bool negative = *text == '-';
    if(negative) text++;
    size_t digits = strspn(text, "0123456789");
    if(!digits || digits > 2) return false;
    int value = (int)g_ascii_strtoll(text, NULL, 10) * 100;
    text += digits;
    if(*text) {
        if(*text != '.' || strlen(text + 1) != 2 || strspn(text + 1, "0123456789") != 2) return false;
        value += (int)g_ascii_strtoll(text + 1, NULL, 10);
    }
    *mbm = negative ? -value : value;
    return true;
}

static bool matching_channel(const char * header, unsigned channel)
{
    unsigned center, primary;
    int end = 0;
    if(sscanf(header, "20MHz, cch20:%2u%n", &primary, &end) == 1) return !header[end] && primary == channel;
    /* For HT40 the report uses the center channel with either primary. */
    return sscanf(header, "40MHz, cch40:%2u, cch20:%2u%n", &center, &primary, &end) == 2 && !header[end] &&
           (center + 2 == channel || center == channel + 2);
}

wifi_tx_power_t wlan_tx_power_read(const wlan_link_t * link, unsigned channel, int mode)
{
    wifi_tx_power_t unknown = {0};
    if(!channel || channel > 14 || mode < WIFI_RATE_AUTO || mode > WIFI_RATE_54) return unknown;
    char station[1024], table[4096];
    if(!read_node(link, "tx_info_msg", station, sizeof(station)) || !g_str_has_prefix(station, "status=station mode\n"))
        return unknown;
    /* Never substitute SIGNAL_POLL's maximum link speed for the sampled rate.
     * Multiple peers, a scan on another channel or a concurrent mode change
     * must not show another transmission's target. */
    const char * key = "\nTx_Data_Rate=";
    char * current   = strstr(station, key);
    if(!current) return unknown;
    current += strlen(key);
    char * end = strchr(current, '\n');
    if(!end || end == current || end - current > 11 || strstr(end, key)) return unknown;
    *end                              = 0;
    static const char * const fixed[] = {
        [WIFI_RATE_24] = "OFDM_24M", [WIFI_RATE_36] = "OFDM_36M", [WIFI_RATE_54] = "OFDM_54M"};
    if(mode != WIFI_RATE_AUTO && strcmp(current, fixed[mode])) return unknown;

    if(!read_node(link, "txpwr_total_dbm", table, sizeof(table))) return unknown;
    g_auto(GStrv) lines = g_strsplit(table, "\n", -1);
    if(g_strv_length(lines) < 4 || !matching_channel(lines[1], channel) || !g_str_has_prefix(lines[2], "rate ") ||
       !strstr(lines[2], " target = min("))
        return unknown;
    wifi_tx_power_t power = {0};
    for(int i = 3; lines[i]; i++) {
        char name[12], paths[4], target[8];
        int offset = 0;
        int fields = sscanf(lines[i], "%11s %3s %7s = %n", name, paths, target, &offset);
        if(fields < 1 || strcmp(name, current)) continue;
        if(power.valid || fields != 3 || strcmp(paths, "1T") || !offset || lines[i][offset] != '(' ||
           !target_mbm(target, &power.mbm))
            return unknown;
        power.valid = true;
    }
    return power;
}

int wlan_param_read(const wlan_link_t * link, wifi_param_t param)
{
    char data[2048];
    if(!wifi_param_count(param) || !read_node(link, nodes[param], data, sizeof(data))) return 0;
    if(param == WIFI_TX_RATE) {
        for(int i = 1; i <= WIFI_RATE_54; i++)
            if(!strcmp(data, rate[i].report)) return i;
    } else {
        const char * key = "\n LPS mode: ";
        char * mode      = strstr(data, key);
        if(!mode) return 0;
        mode += strlen(key);
        char * end = strchr(mode, '\n');
        if(!end || strstr(end, key)) return 0;
        *end = 0;
        for(int i = 1; i <= WIFI_LPS_MAX; i++)
            if(!strcmp(mode, lps[i].report)) return i;
    }
    return 0;
}

const char * wlan_param_write(const wlan_link_t * link, wifi_param_t param, int expected, int choice)
{
    if(choice <= 0 || choice > wifi_param_count(param) || !expected || wlan_param_read(link, param) != expected)
        return "参数已变化，请重新选择";
    if(choice == expected) return NULL;
    int fd = open_node(link, nodes[param], O_WRONLY);
    if(fd < 0) return "无法写入无线设置";
    const char * cmd = (param == WIFI_TX_RATE ? rate : lps)[choice].command;
    ssize_t len      = strlen(cmd);
    bool ok          = write(fd, cmd, len) == len;
    close(fd);
    return ok ? NULL : "无法写入无线设置";
}
