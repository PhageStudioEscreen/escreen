#include <stdio.h>
#include <stdlib.h>
#include <limits.h>
#include <linux/limits.h>
#include <ctype.h>
#include <time.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/time.h>
#include <sys/socket.h>
#include <netinet/in.h>
#include <ifaddrs.h>
#include <net/if.h>
#include <arpa/inet.h>
#include <signal.h>
#include <dirent.h>
#include <unistd.h>
#include "cJSON.h"
#include "menu.h"
#include "pgs_modules.h"
#include "pgs_utils.h"
#include "pgs_transition.h"
#include "net_icons.h"

/* Share dir holding menu/ and apps/ (see pgs_share_dir() in pgs_utils.h).
 * Paths are built at runtime (env PGS_SHARE_DIR overrides the installed
 * /usr/share/pgs), so they need helper functions - C cannot splice a
 * function call into a string literal. */
static char pgs_share_menu_buf[PATH_MAX];
static char pgs_share_app_buf[PATH_MAX];
static char pgs_menu_config_buf[PATH_MAX];

const char * pgs_share_menu_path(void)
{
    snprintf(pgs_share_menu_buf, sizeof(pgs_share_menu_buf),
             "%s/menu", pgs_share_dir());
    return pgs_share_menu_buf;
}

const char * pgs_share_app_path(void)
{
    snprintf(pgs_share_app_buf, sizeof(pgs_share_app_buf),
             "%s/apps", pgs_share_dir());
    return pgs_share_app_buf;
}

const char * pgs_menu_config_path(void)
{
    snprintf(pgs_menu_config_buf, sizeof(pgs_menu_config_buf),
             "%s/resources/config.json", pgs_share_menu_path());
    return pgs_menu_config_buf;
}
#define PGS_MENU_DEFAULT_LANGUAGE "zh-cn"

// static lv_style_t ui_line_style;
static lv_obj_t * ui_container;
static lv_obj_t * ui_container_apps;
static lv_group_t * ui_group;
static void (*ui_key_cb)(uint32_t keycode);

static struct _pgs_list global_list;

/* ---- menu v2 selection choreography ---------------------------------------
 * A single self-driven animation moves the row AND rescales the outgoing /
 * incoming cards on one timeline, so slide and zoom stay in lock-step:
 *
 *   [ 0 .. SEL_MS_MOVE ] row scrolls + cards scale/fade (ease-out cubic)
 *
 * LVGL's own smooth slide comes from LV_OBJ_FLAG_SCROLL_ON_FOCUS ->
 * scroll_to_view(ANIM_ON); this design replaces it (the flag is cleared on
 * the cards) so only our timeline moves anything. The card visual size is a
 * render-only TRANSFORM_SCALE - transform does not take part in layout,
 * which is exactly why the size has to be animated explicitly instead of
 * being left to a style transition.
 *
 * The first/last cards can only be *centered* because the row carries
 * symmetric side padding of half a card: without it the scroll range ends
 * before their centering target and lv_obj_scroll_by_bounded() would clamp
 * the move away (they would "scale but never slide").
 * -------------------------------------------------------------------------- */
#define CARD_SCALE_NEIGHBOR 213  /*  80/96 px (LV_SCALE_NONE = 256) */
#define CARD_SCALE_SELECTED 277  /* 104/96 px */
#define CARD_OPA_NEIGHBOR   158  /* ~62% */
#define CARD_OPA_SELECTED   LV_OPA_COVER

/* Press feedback: the selected card shrinks to ~90% while held, then springs
 * back with an ease-out curve on release. PRESS_MS is the fast shrink-down;
 * SPRING_MS is the slightly slower, softer return. */
#define PRESS_SCALE  250   /* ~90% of selected (277 * 0.9 ~= 250) */
#define PRESS_MS     80
#define SPRING_MS    180
#define CARD_Y_LIFT         (-12)  /* selected card lifted above the middle */

/* Whole selection timeline: row scroll + both cards' scale/opacity on one
 * clock (see sel_anim_exec). */
#define SEL_MS_MOVE     240

/* False while the row is still being built: lv_group_add_obj() auto-focuses
 * the very first button (lv_group_refocus), and that early FOCUSED must not
 * start a selection transition. The real initial selection is applied at
 * the end of pgs_apps_menu_init(). */
static bool menu_ui_ready;

/* App-name render stack: 4 black labels (offset 1 px L/R/U/D, forming a
 * pseudo outline / soft shadow around the glyphs) + the white foreground
 * label. LVGL 9.2 has no native label outline, so the stack is refreshed by
 * app_name_set_text() instead of one widget holding one text.
 * The subtitle ("author · version") lives separately in the top-right
 * corner - secondary info, kept out of the central reading zone. */
#define OUTLINE_COUNT 4
#define APP_NAME_Y 175 /* label top edge; matches the card-row geometry */
static const int8_t OUTLINE_DX[OUTLINE_COUNT] = {-1, 1, 0, 0};
static const int8_t OUTLINE_DY[OUTLINE_COUNT] = {0, 0, -1, 1};
static lv_obj_t * ui_label_app_outline[OUTLINE_COUNT];

/* Position indicator: one small dot under the carousel showing WHICH card is
 * selected (window-page style cue without the "6/9" digits). Dots are static
 * per row; only brightness follows the selection. Skipped for single-app or
 * oversized (> POS_DOT_MAX) rows. */
#define POS_DOT_MAX   12
#define POS_DOT_Y     208 /* clear of the name glyphs + outline (<= 200) and
                           * the bottom divider at screen_h - 5 */
#define POS_DOT_W     4
#define POS_DOT_GAP   6
/* ---- breathing selected card ------------------------------------------------
 * The selected card's opacity oscillates gently around full brightness
 * (a "breathing" pulse) so the current selection feels alive rather than
 * static. Driven by a lv_timer on the selected button; the timer is stopped
 * and restarted on every selection change so exactly one card breathes.
 *
 * The pulse is a true sine wave: brightness rises smoothly to the peak,
 * falls smoothly to the trough, and rises again - no discontinuity at the
 * extremes (an earlier quadratic "triangle" version snapped from bright to
 * dark at the top because the two eased halves met with mismatched
 * velocity). A 33-entry quarter-sine lookup keeps it float-free on the
 * MCU-class target while staying C1-continuous across the whole cycle. */
#define BREATH_PERIOD_MS  2600   /* one full in-out cycle */
/* The breath oscillates AROUND the selected card's resting opacity, never
 * dipping into the neighbor range - that would read as a second, slower
 * selection transition. LO = the resting value (CARD_OPA_SELECTED = 255 is
 * the cap, so we breathe just below it: 235..255). HI = LV_OPA_COVER. */
#define BREATH_OPA_HI     LV_OPA_COVER   /* 255 */
#define BREATH_OPA_LO     235              /* just below resting - subtle */
#define BREATH_LUT_N      33               /* quarter-wave samples, 0..32 */

/* Quarter sine: lut[i] = round(sin(i / (N-1) * PI/2) * 1000), i = 0..N-1.
 * Generated with: python3 -c "import math; print([round(math.sin(i/32*math.pi/2)*1000) for i in range(33)])" */
static const uint16_t breath_sin_lut[BREATH_LUT_N] = {
        0,   49,   98,  147,  195,  243,  290,  337,  383,  428,
      471,  514,  556,  596,  634,  672,  707,  741,  773,  803,
      831,  858,  882,  904,  924,  942,  957,  970,  981,  989,
      995,  999, 1000
};

static lv_timer_t * g_breath_timer;
static lv_obj_t   * g_breath_btn;       /* the button currently breathing */
static uint32_t     g_breath_phase;     /* ms accumulated, wraps at period */

static void breath_stop(void);          /* forward decl: breath_start calls it */

static void breath_timer_cb(lv_timer_t * t)
{
    (void)t;
    if(g_breath_btn == NULL) return;

    g_breath_phase += 33; /* ~30 fps tick */
    if(g_breath_phase >= BREATH_PERIOD_MS) g_breath_phase -= BREATH_PERIOD_MS;

    /* Full-wave: 0->1000->0->1000->0 across the period. The lut gives the
     * rising quarter; the falling quarters mirror it. */
    uint32_t quarter = BREATH_PERIOD_MS / 4;
    uint32_t q  = (g_breath_phase / quarter) % 4;
    uint32_t ip = g_breath_phase % quarter;
    uint32_t li = (ip * (BREATH_LUT_N - 1)) / quarter;
    if(li > BREATH_LUT_N - 1) li = BREATH_LUT_N - 1;
    uint32_t s = breath_sin_lut[li];                 /* 0..1000, rising */

    uint32_t tri;  /* 0..1000, the breathing envelope */
    switch(q) {
        case 0: tri = s;         break;  /* trough -> peak */
        case 1: tri = 1000 - s;  break;  /* peak -> trough */
        case 2: tri = s;         break;  /* trough -> peak */
        default:tri = 1000 - s;  break;  /* peak -> trough */
    }

    lv_opa_t opa = (lv_opa_t)(BREATH_OPA_LO +
                   ((BREATH_OPA_HI - BREATH_OPA_LO) * tri) / 1000);
    lv_obj_set_style_opa(g_breath_btn, opa, 0);
}

static void breath_start(lv_obj_t * btn)
{
    if(btn == g_breath_btn && g_breath_timer != NULL) return; /* already */

    breath_stop();
    g_breath_btn   = btn;
    /* Start at the PEAK of the sine (tri=1000 -> opa=HI=255) so the first
     * timer tick continues smoothly from the card_look() value of
     * CARD_OPA_SELECTED. Starting at phase=0 (trough) would snap from 255
     * down to LO and read as a flash. Phase = PERIOD/4 is the first peak. */
    g_breath_phase = BREATH_PERIOD_MS / 4;
    /* 33 ms ~ 30 fps: smooth enough for a slow pulse, cheap on the MCU. */
    g_breath_timer = lv_timer_create(breath_timer_cb, 33, NULL);
}

static void breath_stop(void)
{
    if(g_breath_timer != NULL) {
        lv_timer_del(g_breath_timer);
        g_breath_timer = NULL;
    }
    /* Do NOT snap the opacity back here: the caller (selection_start or
     * the shutdown guard) is about to set the card's final look via
     * card_look() or destroy it, and a synthetic snap to CARD_OPA_SELECTED
     * would flash one frame at full brightness before that. Just forget
     * the button - the breath envelope's last value is left in place and
     * immediately overwritten by the next card_look(). */
    g_breath_btn = NULL;
}

static lv_obj_t * ui_pos_dots[POS_DOT_MAX];
static uint32_t   g_pos_dot_cnt;

/* Screen chrome: brand lockup (top-left: gradient accent bar + tracked-out
 * wordmark + spec tag) and the key-hint bar (bottom-right; the key glyphs
 * sit on tinted rounded keycaps). All are static once created in init. */
static lv_obj_t * ui_label_model;

/* Live network status, top-right corner: one line laid out as
 * [accent bar] [wifi name · wifi IP] [wifi glyph]  [accent bar] [wired
 * IP] [wired glyph], right-anchored. EVERY entry carries its own accent
 * bar. A slot shows when its NIC hardware physically exists (even with
 * no carrier link): NIC present but NOT LINKED -> texts hide and the
 * bar turns dusty red (wifi side swaps to the struck-through glyph);
 * NIC absent -> the slot hides entirely (no wifi content without a wifi
 * NIC). Linked bars are the azure->rose pair sampled from the aurora
 * background (same as the ESCREEN lockup top-left #6f9fe8 -> #c07098);
 * down bars are the dusty red #e07070 -> #902f2f.
 * Refreshed by a slow lv_timer. */
#define NETREFRESH_MS     5000
#define NET_MAX_ROWS      4
#define NET_ROW_TEXT_MAX  96       /* per-entry text buffer (SSID · IP fits) */

/* Corner geometry (container 536x240): */
#define NET_ICON_SIZE   18          /* glyph object size, canvas ink rows ~3-13 */
#define NET_ICON_TOP    5           /* icon top offset; pushes the whole group
                                     * (labels ride OUT_LEFT_MID on the icons)
                                     * clear of the 5 px top divider bar */
#define NET_GAP_TI      6           /* text-to-own-icon gap */
#define NET_GAP_ENTRY   16          /* gap between the two entries (was 10;
                                     * user asked for more air before the
                                     * wired entry's accent bar) */
#define NET_GAP_BAR     6           /* entry's accent bar to its label gap
                                     * (same as the ESCREEN bar->wordmark) */
#define NET_EDGE        8           /* right inset; mirrors the ESCREEN lockup's
                                     * 8 px left inset, clears the bezel/housing
                                     * overlap at the screen edge */

/* Accent bar palettes: linked = the aurora-sampled azure->rose pair
 * (identical to the ESCREEN lockup bar); NIC present but not linked =
 * dusty red, staying in the same desaturated family. */
#define NET_BAR_HOT       0x6f9fe8 /* linked: dusty azure (top)    */
#define NET_BAR_DEEP      0xc07098 /* linked: dusty rose  (bottom) */
#define NET_BAR_DOWN_HOT  0xe07070 /* down: dusty red     (top)    */
#define NET_BAR_DOWN_DEEP 0x902f2f /* down: dark red      (bottom) */

static lv_obj_t * ui_net_label_wifi;   /* "SSID · IP" */
static lv_obj_t * ui_net_icon_wifi;    /* 3-arc wifi glyph / wifi_off when down */
static lv_obj_t * ui_net_label_wired;  /* wired IP only */
static lv_obj_t * ui_net_icon_wired;   /* globe glyph */
static lv_obj_t * ui_net_bar_wifi;     /* accent bar leading the wifi entry */
static lv_obj_t * ui_net_bar_wired;    /* accent bar leading the wired entry */

typedef struct {
    char     name[16];   /* kernel interface name (sort/lookup key) */
    uint32_t ip;         /* network order, as returned by inet_ntop */
    char     ip_str[24];
    bool     wifi;       /* wireless interface (vs wired/usb-gadget) */
    char     label[40];  /* displayed network name (SSID / NM name) */
} net_row_t;

/* Interface-name heuristics for the icon: common wireless prefixes first,
 * everything else with a carrier link counts as wired (eth*, en*, usb*,
 * enx* MAC-named usb nics, ...). */
static bool net_name_is_wifi(const char * n)
{
    return (strncmp(n, "wlan", 4) == 0) ||
           (strncmp(n, "mlan", 4) == 0) ||
           (strncmp(n, "mlw",  3) == 0) ||
           (strncmp(n, "wl",   2) == 0) ||
           (strncmp(n, "ath",  3) == 0);
}

/* An interface qualifies only when it has a real carrier link: IFF_UP and
 * operstate "up"/"dormant". This drops VPN/tunnel/mesh interfaces (their
 * operstate stays "unknown" on this kernel) so the corner shows the actual
 * hardware the device owns - the usb gadget nic and the wifi station.
 * Sorted by interface name for a stable order. Returns the number of rows,
 * or -1/0 on error / none found. */
static bool net_link_up(const char * ifname)
{
    char path[128], state[16] = "";
    lv_snprintf(path, sizeof(path), "/sys/class/net/%s/operstate", ifname);
    FILE * f = fopen(path, "r");
    if(f == NULL) {
        return false;   /* no sysfs entry: treat as down */
    }
    if(fgets(state, sizeof(state), f) != NULL) {
        state[strcspn(state, "\r\n")] = '\0';
    }
    fclose(f);
    return(strcmp(state, "up") == 0 || strcmp(state, "dormant") == 0);
}

/* Physical-NIC presence scan (carrier-independent): /sys/class/net entries
 * owning a "device" symlink are real hardware - lo, veth, tun/tap and the
 * other virtual nics have none. wifi vs wired by the same name-prefix
 * heuristic. Lets net_refresh distinguish "no such NIC" (the slot hides
 * entirely) from "NIC present, no carrier link" (slot shows the down state
 * with a red bar). */
static void net_scan_hw(bool *wifi, bool *wired)
{
    *wifi  = false;
    *wired = false;

    DIR * d = opendir("/sys/class/net");
    if(d == NULL) {
        return;
    }
    struct dirent * de;
    while((de = readdir(d)) != NULL) {
        char path[256];
        if(de->d_name[0] == '.') {
            continue;
        }
        lv_snprintf(path, sizeof(path), "/sys/class/net/%s/device",
                    de->d_name);
        if(access(path, F_OK) != 0) {
            continue;                       /* virtual interface */
        }
        if(net_name_is_wifi(de->d_name)) {
            *wifi = true;
        } else {
            *wired = true;   /* eth/enp/usb/...: wired or usb-gadget nic */
        }
    }
    closedir(d);
}

static int net_list_rows(net_row_t * rows, int max)
{
    struct ifaddrs * ifa = NULL;
    int n = 0;

    if(getifaddrs(&ifa) != 0) {
        return 0;
    }
    for(struct ifaddrs * cur = ifa; cur != NULL; cur = cur->ifa_next) {
        if(n >= max || cur->ifa_addr == NULL || cur->ifa_name == NULL) {
            continue;
        }
        if(cur->ifa_addr->sa_family != AF_INET) {
            continue;
        }
        if(!(cur->ifa_flags & IFF_UP) || (cur->ifa_flags & IFF_LOOPBACK)) {
            continue;
        }
        if(!net_link_up(cur->ifa_name)) {
            continue;
        }
        /* Skip link-local APIPA (169.254.x.x): no useful connectivity. */
        struct sockaddr_in * sa = (struct sockaddr_in *) cur->ifa_addr;
        if((ntohl(sa->sin_addr.s_addr) & 0xFFFF0000u) == 0xA9FE0000u) {
            continue;
        }
        net_row_t * r = &rows[n];
        strncpy(r->name, cur->ifa_name, sizeof(r->name) - 1);
        r->name[sizeof(r->name) - 1] = '\0';
        r->ip = sa->sin_addr.s_addr;
        inet_ntop(AF_INET, &r->ip, r->ip_str, sizeof(r->ip_str));
        r->wifi = net_name_is_wifi(cur->ifa_name);
        n++;
    }
    freeifaddrs(ifa);

    /* Sort: wifi entries FIRST (user order: wifi, then wired), same kind
     * keeps interface name as a stable tie-breaker. */
    for(int i = 1; i < n; i++) {
        net_row_t key = rows[i];
        int j = i - 1;
        bool row_after_key = false;
        while(j >= 0) {
            if(rows[j].wifi != key.wifi) {
                row_after_key = !rows[j].wifi; /* wifi rows rise to top */
            } else {
                row_after_key = strcmp(rows[j].name, key.name) > 0;
            }
            if(!row_after_key) {
                break;
            }
            rows[j + 1] = rows[j];
            j--;
        }
        rows[j + 1] = key;
    }
    return n;
}

/* Link-type glyphs are genuine Microsoft Fluent System Icons (MIT license,
 * @fluentui/svg-icons package: virtual_network_24 for usb/wired - the
 * globe-with-meridians "network" glyph chosen over the PCI-looking
 * network_adapter - plus wifi_1, the full 3-arc tray glyph, and wifi_off,
 * the struck-through wifi for the no-connection state), rasterised
 * offline into net_icons.h as raw ARGB8888 arrays. Same neutral grey ink
 * regardless of state (no coloured icons by request). OPPOSans has no
 * icon glyphs, so nothing depends on the font. */
enum { NET_ICON_WIFI = 0, NET_ICON_ETH = 1, NET_ICON_OFF = 2 };

static lv_image_dsc_t g_net_icon_eth = {
    .header = {
        .magic  = LV_IMAGE_HEADER_MAGIC,
        .cf     = LV_COLOR_FORMAT_ARGB8888,
        .flags  = 0,
        .w      = NET_ICON_W,
        .h      = NET_ICON_H,
        .stride = NET_ICON_W * 4,
    },
    .data_size = sizeof(g_fluent_eth_argb),
    .data      = (const uint8_t *) g_fluent_eth_argb,
};
static lv_image_dsc_t g_net_icon_wifi = {
    .header = {
        .magic  = LV_IMAGE_HEADER_MAGIC,
        .cf     = LV_COLOR_FORMAT_ARGB8888,
        .flags  = 0,
        .w      = NET_ICON_W,
        .h      = NET_ICON_H,
        .stride = NET_ICON_W * 4,
    },
    .data_size = sizeof(g_fluent_wifi_argb),
    .data      = (const uint8_t *) g_fluent_wifi_argb,
};
static lv_image_dsc_t g_net_icon_off = {
    .header = {
        .magic  = LV_IMAGE_HEADER_MAGIC,
        .cf     = LV_COLOR_FORMAT_ARGB8888,
        .flags  = 0,
        .w      = NET_ICON_W,
        .h      = NET_ICON_H,
        .stride = NET_ICON_W * 4,
    },
    .data_size = sizeof(g_fluent_wifi_off_argb),
    .data      = (const uint8_t *) g_fluent_wifi_off_argb,
};

/* Fetch the wifi SSID of an interface from NetworkManager (GENERAL.CONNECTION
 * on a wifi device IS the SSID; wired profile names are never shown).
 * Blocking with a short timeout; SIGCHLD
 * is ignored process-wide (harmless: apps launch through D-Bus). Empty
 * string when nmcli is missing, the manager is absent, or the query fails.
 * Returns true when a non-empty label was written into out. */
static bool net_query_label(const char * ifname, char * out, size_t out_sz)
{
    char cmd[256];
    char line[128];
    FILE * f;

    out[0] = '\0';
    lv_snprintf(cmd, sizeof(cmd),
                "timeout 1 nmcli -g GENERAL.CONNECTION device show %s 2>/dev/null",
                ifname);
    signal(SIGCHLD, SIG_IGN);
    f = popen(cmd, "r");
    if(f == NULL) {
        return false;
    }
    if(fgets(line, sizeof(line), f) != NULL) {
        line[strcspn(line, "\r\n")] = '\0';
        if(line[0] != '\0' && strcmp(line, "--") != 0) {
            strncpy(out, line, out_sz - 1);
            out[out_sz - 1] = '\0';
        }
    }
    pclose(f);
    return out[0] != '\0';
}

/* Recolour an accent bar (its gradient stays vertical). */
static void net_bar_set(lv_obj_t * bar, uint32_t hot, uint32_t deep)
{
    lv_obj_set_style_bg_color(bar, lv_color_hex(hot), 0);
    lv_obj_set_style_bg_grad_color(bar, lv_color_hex(deep), 0);
}

/* One ESCREEN-lockup-identical accent bar (3x16, rounded, opa 90), hidden
 * until net_refresh shows/anchors it; per-state colours via net_bar_set. */
static lv_obj_t * create_net_accent_bar(lv_obj_t * parent)
{
    lv_obj_t * nb = lv_obj_create(parent);
    lv_obj_remove_style_all(nb);
    lv_obj_set_size(nb, 3, 16);
    lv_obj_set_style_radius(nb, LV_RADIUS_CIRCLE, 0);
    lv_obj_set_style_bg_color(nb, lv_color_hex(NET_BAR_HOT), 0);
    lv_obj_set_style_bg_grad_color(nb, lv_color_hex(NET_BAR_DEEP), 0);
    lv_obj_set_style_bg_grad_dir(nb, LV_GRAD_DIR_VER, 0);
    lv_obj_set_style_bg_opa(nb, LV_OPA_90, 0);
    lv_obj_clear_flag(nb, LV_OBJ_FLAG_CLICKABLE | LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_add_flag(nb, LV_OBJ_FLAG_HIDDEN);
    return nb;
}

/* Rebuild the corner from a fresh interface scan.
 * One line, left-to-right: [accent bar] [wifi name · wifi IP] [wifi glyph]
 * then [accent bar] [wired IP] [wired glyph], right-anchored. Each entry
 * carries its OWN glyph AND its own accent bar. Slot visibility follows
 * HARDWARE presence (net_scan_hw): no such NIC -> the slot hides
 * completely; NIC present without a carrier link -> texts hide, the wifi
 * side swaps to the struck-through glyph and the bar shows dusty red.
 * Each bar anchors to the left edge of its entry. */
static void net_toggle(lv_obj_t * o, bool show)
{
    if(show) {
        lv_obj_remove_flag(o, LV_OBJ_FLAG_HIDDEN);
    } else {
        lv_obj_add_flag(o, LV_OBJ_FLAG_HIDDEN);
    }
}

static void net_refresh(void)
{
    static net_row_t rows[NET_MAX_ROWS];
    int n = net_list_rows(rows, NET_MAX_ROWS);

    /* PGS_FAKE_WIFI=MySSID injects a synthetic wifi row (sim-only preview
     * of the wifi entry the corner shows on a real wifi device). The sort
     * puts wifi first, so the fake row is picked up as the wifi entry. */
    const char * fake_ssid = getenv("PGS_FAKE_WIFI");
    /* "down" previews the NIC-present-but-not-linked red-bar state a real
     * unassociated wifi device hits (sim-only). */
    bool fake_down = (fake_ssid != NULL && strcmp(fake_ssid, "down") == 0);
    if(!fake_down && n > 0 && n < NET_MAX_ROWS && fake_ssid != NULL &&
       fake_ssid[0] != '\0' && fake_ssid[0] != '0') {
        strncpy(rows[n].name, "wlan0", sizeof(rows[n].name) - 1);
        rows[n].name[sizeof(rows[n].name) - 1] = '\0';
        rows[n].wifi = true;
        rows[n].ip = 0;   /* display-only */
        strncpy(rows[n].ip_str, "10.8.0.21", sizeof(rows[n].ip_str) - 1);
        rows[n].ip_str[sizeof(rows[n].ip_str) - 1] = '\0';
        strncpy(rows[n].label, fake_ssid, sizeof(rows[n].label) - 1);
        rows[n].label[sizeof(rows[n].label) - 1] = '\0';
        n++;
    }

    /* First wifi entry -> "SSID · IP" (SSID from NetworkManager, interface
     * name as fallback); first wired entry -> IP only. */
    char wifi_txt[NET_ROW_TEXT_MAX] = "";
    char wired_txt[NET_ROW_TEXT_MAX] = "";
    bool have_wifi = false, have_wired = false;
    for(int i = 0; i < n; i++) {
        if(rows[i].wifi) {
            if(have_wifi) {
                continue;   /* one wifi entry shown */
            }
            if(rows[i].label[0] == '\0') {
                net_query_label(rows[i].name, rows[i].label,
                                sizeof(rows[i].label));
            }
            const char * name =
                rows[i].label[0] ? rows[i].label : rows[i].name;
            lv_snprintf(wifi_txt, sizeof(wifi_txt), "%s · %s",
                        name, rows[i].ip_str);
            have_wifi = true;
        } else {
            if(have_wired) {
                continue;   /* one wired entry shown */
            }
            lv_snprintf(wired_txt, sizeof(wired_txt), "%s",
                        rows[i].ip_str);
            have_wired = true;
        }
    }
    /* Hardware presence decides what shows (NIC absent -> slot hides;
     * NIC present but unlinked -> down state). */
    bool hw_wifi = false, hw_wired = false;
    net_scan_hw(&hw_wifi, &hw_wired);
    if(fake_down) {
        hw_wifi = true;
    }
    bool wifi_shown  = have_wifi  || hw_wifi;
    bool wired_shown = have_wired || hw_wired;

    net_toggle(ui_net_label_wifi,  have_wifi);
    net_toggle(ui_net_icon_wifi,   wifi_shown);
    net_toggle(ui_net_bar_wifi,    wifi_shown);
    net_toggle(ui_net_label_wired, have_wired);
    net_toggle(ui_net_icon_wired,  wired_shown);
    net_toggle(ui_net_bar_wired,   wired_shown);
    if(!wifi_shown && !wired_shown) {
        return;   /* no NIC hardware present: corner stays empty */
    }
    /* Unlinked wifi side swaps to the struck-through glyph. */
    lv_image_set_src(ui_net_icon_wifi,
                     have_wifi ? &g_net_icon_wifi : &g_net_icon_off);

    /* Right-anchored chain, wired entry rightmost; every entry reads
     * [bar] [label] [glyph], down entries have no label so their bar
     * anchors to the glyph instead. */
    if(wired_shown) {
        lv_obj_align(ui_net_icon_wired, LV_ALIGN_TOP_RIGHT,
                     -NET_EDGE, NET_ICON_TOP);
        if(have_wired) {
            lv_label_set_text(ui_net_label_wired, wired_txt);
            lv_obj_align_to(ui_net_label_wired, ui_net_icon_wired,
                            LV_ALIGN_OUT_LEFT_MID, -NET_GAP_TI, 0);
            net_bar_set(ui_net_bar_wired, NET_BAR_HOT, NET_BAR_DEEP);
            lv_obj_align_to(ui_net_bar_wired, ui_net_label_wired,
                            LV_ALIGN_OUT_LEFT_MID, -NET_GAP_BAR, 0);
        } else {
            net_bar_set(ui_net_bar_wired,
                        NET_BAR_DOWN_HOT, NET_BAR_DOWN_DEEP);
            lv_obj_align_to(ui_net_bar_wired, ui_net_icon_wired,
                            LV_ALIGN_OUT_LEFT_MID, -NET_GAP_TI, 0);
        }
    }
    if(wifi_shown) {
        if(wired_shown) {
            lv_obj_t * anchor = have_wired
                ? (lv_obj_t *) ui_net_label_wired
                : (lv_obj_t *) ui_net_bar_wired;
            lv_obj_align_to(ui_net_icon_wifi, anchor,
                            LV_ALIGN_OUT_LEFT_MID, -NET_GAP_ENTRY, 0);
        } else {
            lv_obj_align(ui_net_icon_wifi, LV_ALIGN_TOP_RIGHT,
                         -NET_EDGE, NET_ICON_TOP);
        }
        if(have_wifi) {
            lv_label_set_text(ui_net_label_wifi, wifi_txt);
            lv_obj_align_to(ui_net_label_wifi, ui_net_icon_wifi,
                            LV_ALIGN_OUT_LEFT_MID, -NET_GAP_TI, 0);
            net_bar_set(ui_net_bar_wifi, NET_BAR_HOT, NET_BAR_DEEP);
            lv_obj_align_to(ui_net_bar_wifi, ui_net_label_wifi,
                            LV_ALIGN_OUT_LEFT_MID, -NET_GAP_BAR, 0);
        } else {
            net_bar_set(ui_net_bar_wifi,
                        NET_BAR_DOWN_HOT, NET_BAR_DOWN_DEEP);
            lv_obj_align_to(ui_net_bar_wifi, ui_net_icon_wifi,
                            LV_ALIGN_OUT_LEFT_MID, -NET_GAP_TI, 0);
        }
    }
}

static void net_timer_cb(lv_timer_t * t)
{
    (void) t;
    net_refresh();
}

static lv_obj_t * ui_label_app;
static lv_obj_t * ui_label_app_sub;

/* Name-change transition state: the stack content is g_name_shown (pointer
 * compare; the name is a stable strdup() owned by the app entry), and a
 * running transition targets g_name_pending until it swaps at its midpoint. */
static const char * g_name_shown;
static const char * g_name_pending;

static void app_name_set_text(const char * name)
{
    /* The foreground label keeps its own LV_SIZE_CONTENT sizing and position;
     * the outline copies just mirror its (content-sized) box so both align. */
    lv_label_set_text(ui_label_app, name);
    for(int i = 0; i < OUTLINE_COUNT; i++) {
        lv_label_set_text(ui_label_app_outline[i], name);
    }
    g_name_shown = name;
}

/* Put the stack back to its resting look (fully opaque, no sink) - used to
 * abort/cancel a running transition. */
static void app_name_settle(void)
{
    for(int i = 0; i < OUTLINE_COUNT; i++) {
        lv_obj_set_style_text_opa(ui_label_app_outline[i], LV_OPA_COVER, 0);
        lv_obj_set_y(ui_label_app_outline[i], APP_NAME_Y + OUTLINE_DY[i]);
    }
    lv_obj_set_style_text_opa(ui_label_app, LV_OPA_COVER, 0);
    lv_obj_set_y(ui_label_app, APP_NAME_Y);
}

/* ---- name transition timeline ---------------------------------------------
 * Fades the whole stack out while sinking it 6 px, swaps the text at the
 * invisible midpoint, then fades back in - one lv_anim clock, same 240 ms as
 * the card timeline, so the name stays in step with the carousel. */
#define NAME_ANIM_MS SEL_MS_MOVE
#define NAME_ANIM_SINK 6

static void name_anim_exec(void * var, int32_t v)
{
    (void)var;

    /* v is elapsed ms on the NAME_ANIM_MS timeline (linear path). */
    int32_t p = v * 1000 / NAME_ANIM_MS;
    if(p > 1000) p = 1000;

    int32_t opa;   /* thousandths */
    int32_t y_ofs;

    if(p <= 500) {
        opa   = 1000 - p * 2;                 /* 1000 -> 0 */
        y_ofs = p * NAME_ANIM_SINK / 500;     /* 0 -> 6   */
    }
    else {
        int32_t q = p - 500;
        opa   = q * 2;                        /* 0 -> 1000 */
        y_ofs = NAME_ANIM_SINK - q * NAME_ANIM_SINK / 500;

        /* swap exactly once, at the invisible midpoint */
        if(g_name_pending != NULL) {
            app_name_set_text(g_name_pending);
            g_name_pending = NULL;
        }
    }

    lv_opa_t opa8 = (lv_opa_t)(opa * LV_OPA_COVER / 1000);
    lv_obj_set_style_text_opa(ui_label_app, opa8, 0);
    for(int i = 0; i < OUTLINE_COUNT; i++) {
        lv_obj_set_style_text_opa(ui_label_app_outline[i], opa8, 0);
    }
    lv_obj_set_y(ui_label_app, APP_NAME_Y + y_ofs);
    for(int i = 0; i < OUTLINE_COUNT; i++) {
        lv_obj_set_y(ui_label_app_outline[i], APP_NAME_Y + OUTLINE_DY[i] + y_ofs);
    }
}

/* Kick off (or retime) a name transition from a FOCUSED event. */
static void app_name_switch(const char * text)
{
    if(text == NULL) return;

    if(text == g_name_shown) {
        /* Already showing this name: cancel any in-flight transition and
         * settle back to the resting look. */
        g_name_pending = NULL;
        lv_anim_del(ui_label_app, name_anim_exec);
        app_name_settle();
        return;
    }
    if(text == g_name_pending) {
        /* Already heading to this name: just let the running clock continue. */
        return;
    }

    /* New target. Drop any running anim so two execs never interleave; if
     * the old one had not swapped yet the label still shows g_name_shown,
     * which is exactly where the new fade starts from. */
    lv_anim_del(ui_label_app, name_anim_exec);
    g_name_pending = text;

    lv_anim_t a;
    lv_anim_init(&a);
    lv_anim_set_var(&a, ui_label_app);
    lv_anim_set_exec_cb(&a, name_anim_exec);
    lv_anim_set_values(&a, 0, NAME_ANIM_MS);
    lv_anim_set_time(&a, NAME_ANIM_MS);
    lv_anim_set_path_cb(&a, lv_anim_path_linear);
    lv_anim_start(&a);
}

struct sel_anim_ctx
{
    lv_obj_t * row;
    lv_obj_t * from_btn;   /* previous selection -> neighbor look */
    lv_obj_t * to_btn;     /* new selection      -> selected look */
    int32_t   scroll_from;
    int32_t   scroll_to;
};
static struct sel_anim_ctx g_sel;

static void card_look(lv_obj_t * btn, bool selected)
{
    int32_t scale = selected ? CARD_SCALE_SELECTED : CARD_SCALE_NEIGHBOR;
    lv_opa_t opa  = selected ? CARD_OPA_SELECTED   : CARD_OPA_NEIGHBOR;

    /* Scale around the card's own center: LVGL's default transform pivot is
     * the TOP-LEFT corner, which would leave a scaled-down neighbor card
     * hanging above the row center instead of centered on it. */
    lv_obj_set_style_transform_pivot_x(btn, LV_PCT(50), 0);
    lv_obj_set_style_transform_pivot_y(btn, LV_PCT(50), 0);

    lv_obj_set_style_transform_scale_x(btn, scale, 0);
    lv_obj_set_style_transform_scale_y(btn, scale, 0);
    /* Lift the selected card a bit so its enlarged bottom edge cannot touch
     * the app-name label underneath it. */
    lv_obj_set_y(btn, selected ? CARD_Y_LIFT : 0);
    lv_obj_set_style_opa(btn, opa, 0);
}

/* ---- position dots ---------------------------------------------------------
 * One dot per card under the carousel (only for rows with 2..POS_DOT_MAX
 * cards). The dot of the selected card is bright, all others dim - a window-
 * page style position cue. Dots are static (created once); only their
 * brightness changes with the selection. */
static void pos_dots_create(uint32_t n_cards)
{
    if(n_cards < 2 || n_cards > POS_DOT_MAX) return; /* nothing / overflow: skip */

    const int32_t total_w = POS_DOT_W * n_cards + POS_DOT_GAP * (n_cards - 1);
    const int32_t row_w   = lv_obj_get_width(ui_container_apps);
    const int32_t start_x = (row_w - total_w) / 2;

    for(uint32_t i = 0; i < n_cards; i++) {
        lv_obj_t * dot = lv_obj_create(ui_container);
        lv_obj_remove_style_all(dot);
        lv_obj_set_size(dot, POS_DOT_W, POS_DOT_W);
        lv_obj_set_style_radius(dot, LV_RADIUS_CIRCLE, 0);
        lv_obj_set_style_bg_color(dot, lv_color_hex(0xffffff), 0);
        lv_obj_set_style_bg_opa(dot, i == 0 ? LV_OPA_COVER : 80, 0);
        lv_obj_set_pos(dot, start_x + i * (POS_DOT_W + POS_DOT_GAP), POS_DOT_Y);
        lv_obj_clear_flag(dot, LV_OBJ_FLAG_CLICKABLE | LV_OBJ_FLAG_SCROLLABLE);
        ui_pos_dots[i] = dot;
    }
    g_pos_dot_cnt = n_cards;
}

/* Light dot `sel` (the currently selected card's position, 0-based). */
static void pos_dots_update(uint32_t sel)
{
    if(g_pos_dot_cnt < 2 || sel >= g_pos_dot_cnt) return;
    for(uint32_t i = 0; i < g_pos_dot_cnt; i++) {
        lv_obj_set_style_bg_opa(ui_pos_dots[i], i == sel ? LV_OPA_COVER : 80, 0);
    }
}

/* Scroll position that centers `btn` in the row. lv_obj_get_x() reports the
 * position relative to the parent's padding box (the left padding is already
 * subtracted), while scrolling spans the full content space including the
 * padding - so add the padding back before computing the target:
 *   scroll + row_w/2 == btn center in full content coordinates. */
static int32_t scroll_centering(lv_obj_t * row, lv_obj_t * btn)
{
    int32_t pad_l = lv_obj_get_style_space_left(row, LV_PART_MAIN);
    int32_t btn_c = lv_obj_get_x(btn) + pad_l + lv_obj_get_width(btn) / 2;
    return btn_c - lv_obj_get_width(row) / 2;
}

static void press_anim_exec(void * var, int32_t v);  /* fwd decl: used in selection_start */

static void sel_anim_exec(void * var, int32_t v)
{
    struct sel_anim_ctx * c = var;
    int32_t p = v * 1000 / SEL_MS_MOVE;
    if(p > 1000) p = 1000;

    /* ease-out cubic 1 - (1-p)^3, p scaled to 0..1000 */
    int32_t q = 1000 - p;
    int32_t e = 1000 - (q * q * q) / 1000000;

    lv_obj_scroll_to_x(c->row,
                       c->scroll_from + (c->scroll_to - c->scroll_from) * e / 1000,
                       LV_ANIM_OFF);

    if(c->from_btn != NULL) {
        int32_t s = CARD_SCALE_SELECTED +
                    (CARD_SCALE_NEIGHBOR - CARD_SCALE_SELECTED) * e / 1000;
        lv_obj_set_style_transform_scale_x(c->from_btn, s, 0);
        lv_obj_set_style_transform_scale_y(c->from_btn, s, 0);
        lv_obj_set_style_opa(c->from_btn,
                             (lv_opa_t)(CARD_OPA_SELECTED +
                             ((int32_t)CARD_OPA_NEIGHBOR - CARD_OPA_SELECTED) * e / 1000), 0);
    }
    if(c->to_btn != NULL) {
        int32_t s = CARD_SCALE_NEIGHBOR +
                    (CARD_SCALE_SELECTED - CARD_SCALE_NEIGHBOR) * e / 1000;
        lv_obj_set_style_transform_scale_x(c->to_btn, s, 0);
        lv_obj_set_style_transform_scale_y(c->to_btn, s, 0);
        lv_obj_set_style_opa(c->to_btn,
                             (lv_opa_t)(CARD_OPA_NEIGHBOR +
                             ((int32_t)CARD_OPA_SELECTED - CARD_OPA_NEIGHBOR) * e / 1000), 0);
    }

    if(p >= 1000) {
        /* snapped endpoints */
        if(c->from_btn != NULL) card_look(c->from_btn, false);
        if(c->to_btn != NULL)   card_look(c->to_btn, true);
        /* Selection settled: start the breathing pulse on the new card.
         * Stopping happens at the next selection_start(), so the old card's
         * breath is cleaned up before its snap-back card_look(). */
        breath_stop();
        if(c->to_btn != NULL) breath_start(c->to_btn);
    }
}

static void selection_start(lv_obj_t * row, lv_obj_t * from_btn, lv_obj_t * to_btn)
{
    if(row == NULL || to_btn == NULL) return;

    /* Stop the previous card's breathing before it gets demoted to the
     * neighbor look - breath_stop() snaps the opacity back first. */
    breath_stop();

    /* Kill any running press-feedback spring on the OLD selected card:
     * if the user was holding it when the selection moved (e.g. via a
     * remote key while the finger was still down), the shrink animation
     * would fight the selection timeline's scale. */
    if(g_sel.to_btn != NULL) {
        lv_anim_del(g_sel.to_btn, press_anim_exec);
    }

    /* Settle the previous endpoints first, but only AFTER a layout pass:
     * the flex layout re-computes every child's y, so any lift applied by
     * card_look() beforehand would be wiped. */
    lv_obj_update_layout(row);
    lv_anim_del(&g_sel, sel_anim_exec);
    if(g_sel.to_btn != NULL) {
        card_look(g_sel.to_btn, true);
    }
    if(g_sel.from_btn != NULL) {
        card_look(g_sel.from_btn, false);
    }
    if(from_btn != NULL) {
        card_look(from_btn, false);
    }

    g_sel.row         = row;
    g_sel.from_btn    = from_btn;
    g_sel.to_btn      = to_btn;
    g_sel.scroll_from = lv_obj_get_scroll_x(row);
    g_sel.scroll_to   = scroll_centering(row, to_btn);
    /* lv_obj_scroll_by_bounded() zeroes negative scroll targets: keep the
     * same convention here so from/to interpolation never fights the clamp. */
    if(g_sel.scroll_to < 0) g_sel.scroll_to = 0;

    lv_anim_t a;
    lv_anim_init(&a);
    lv_anim_set_var(&a, &g_sel);
    lv_anim_set_exec_cb(&a, sel_anim_exec);
    lv_anim_set_values(&a, 0, SEL_MS_MOVE);
    lv_anim_set_time(&a, SEL_MS_MOVE);
    lv_anim_set_path_cb(&a, lv_anim_path_linear);
    lv_anim_start(&a);
}

static char full_path[PATH_MAX];
static char icon_path[PATH_MAX];
static char full_name[PATH_MAX];

struct pgs_app_meta
{
    char * name;
    char * version;
    char * author;
    int index;
};

struct pgs_app_item
{
    char * id;
    char * path;
    struct pgs_app_meta meta;
};

struct pgs_menu_config
{
    char language[16];
    char current[PATH_MAX];
};

static struct pgs_menu_config global_config;

/* menu v2 resources live in <share>/menu/resources/ (generated by
 * tools/make_menu_assets.py; not tracked in git). All of them are optional:
 * anything missing degrades to the stock look. */
static lv_obj_t * create_menu_image(const char * file_name, int x_ofs, int y_ofs)
{
    char path[PATH_MAX];
    lv_snprintf(path, sizeof(path), "%s/resources/%s", pgs_share_menu_path(), file_name);

    const lv_image_dsc_t * img = pgs_libpng_decode(path);
    if(img == NULL) {
        return NULL;
    }

    lv_obj_t * im = lv_image_create(ui_container);
    lv_image_set_src(im, img);
    lv_obj_set_width(im, img->header.w);
    lv_obj_set_height(im, img->header.h);
    lv_obj_clear_flag(im, LV_OBJ_FLAG_CLICKABLE | LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_align(im, LV_ALIGN_TOP_MID, x_ofs, y_ofs);
    return im;
}

/* menu v2 animated background: looping aurora mp4 matching the display
 * resolution (aurora_<W>x<H>.mp4), the only menu background - the static
 * img_bg image was removed. Requires LV_USE_FFMPEG and a decodable file;
 * returns NULL (black container shows) otherwise. */
static lv_obj_t * create_video_background(void)
{
#if LV_USE_FFMPEG
    lv_obj_t * video;
    char video_path[PATH_MAX];
    int w = lv_disp_get_hor_res(lv_disp_get_default());
    int h = lv_disp_get_ver_res(lv_disp_get_default());

    lv_snprintf(video_path, sizeof(video_path), "%s/resources/aurora_%dx%d.mp4",
                pgs_share_menu_path(), w, h);
    if(access(video_path, R_OK) != 0) {
        printf("menu: %s missing - keeping the plain background\n", video_path);
        return NULL;
    }

    video = lv_ffmpeg_player_create(ui_container);
    lv_obj_set_size(video, w, h);
    lv_obj_set_pos(video, 0, 0);
    lv_obj_clear_flag(video, LV_OBJ_FLAG_CLICKABLE | LV_OBJ_FLAG_SCROLLABLE);
    lv_ffmpeg_player_set_auto_restart(video, true); /* seamless loop */

    /* set_src() already decodes the first frame; then resume playback so the
     * auto-restart loop keeps the clip seamless. */
    lv_ffmpeg_player_set_src(video, video_path);
    lv_ffmpeg_player_set_cmd(video, LV_FFMPEG_PLAYER_CMD_START);

    printf("menu: video background %s\n", video_path);
    return video;
#else
    return NULL;
#endif
}

/* Bottom vignette (scrim): darken the lower band of the background so the
 * app name, the bottom divider and the lower card edges stay readable on
 * bright frames. Vertical two-stop gradient - fully transparent at the top
 * edge of the band ramping to ~75% black at the screen bottom. Must be
 * created after the background and before the label/card row: creation
 * order = z-order inside ui_container. Works for the static-image fallback
 * too. */
static lv_obj_t * create_bottom_scrim(void)
{
    int w = lv_disp_get_hor_res(lv_disp_get_default());
    int h = lv_disp_get_ver_res(lv_disp_get_default());
    const int scrim_h = 96;

    if(scrim_h > h) {
        return NULL;
    }

    lv_obj_t * scrim = lv_obj_create(ui_container);
    lv_obj_remove_style_all(scrim);
    lv_obj_set_size(scrim, w, scrim_h);
    lv_obj_set_pos(scrim, 0, h - scrim_h);

    lv_obj_set_style_bg_opa(scrim, LV_OPA_COVER, 0);
    lv_obj_set_style_bg_color(scrim, lv_color_black(), 0);      /* top stop */
    lv_obj_set_style_bg_grad_color(scrim, lv_color_black(), 0); /* bottom stop */
    lv_obj_set_style_bg_main_opa(scrim, LV_OPA_TRANSP, 0);
    lv_obj_set_style_bg_grad_opa(scrim, 191, 0);
    lv_obj_set_style_bg_grad_dir(scrim, LV_GRAD_DIR_VER, 0);

    lv_obj_clear_flag(scrim, LV_OBJ_FLAG_CLICKABLE | LV_OBJ_FLAG_SCROLLABLE);
    return scrim;
}

/* Top vignette (scrim), the macOS-menu-bar counterpart of create_bottom_scrim:
 * soft black at the very top edge fading to fully transparent over 34 px, so
 * the brand lockup and the app subtitle stay readable on bright aurora frames
 * and the top band reads as deliberate chrome instead of floating text. Same
 * creation-order contract: after the background, before the corner widgets. */
static lv_obj_t * create_top_scrim(void)
{
    int w = lv_disp_get_hor_res(lv_disp_get_default());
    int h = lv_disp_get_ver_res(lv_disp_get_default());
    const int scrim_h = 34;

    if(scrim_h > h) {
        return NULL;
    }

    lv_obj_t * scrim = lv_obj_create(ui_container);
    lv_obj_remove_style_all(scrim);
    lv_obj_set_size(scrim, w, scrim_h);
    lv_obj_set_pos(scrim, 0, 0);

    lv_obj_set_style_bg_opa(scrim, LV_OPA_COVER, 0);
    lv_obj_set_style_bg_color(scrim, lv_color_black(), 0);       /* top stop */
    lv_obj_set_style_bg_grad_color(scrim, lv_color_black(), 0);  /* bottom stop */
    lv_obj_set_style_bg_main_opa(scrim, 96, 0);                  /* ~38 %, light touch */
    lv_obj_set_style_bg_grad_opa(scrim, LV_OPA_TRANSP, 0);
    lv_obj_set_style_bg_grad_dir(scrim, LV_GRAD_DIR_VER, 0);

    lv_obj_clear_flag(scrim, LV_OBJ_FLAG_CLICKABLE | LV_OBJ_FLAG_SCROLLABLE);
    return scrim;
}

/* PS5-style focus band: two stacked half-bands (upper half fades in, lower
 * half fades out) that darken ~35 % across the card row so the cards and
 * the large app title pop against bright aurora mids. Pure decoration -
 * click-through, no layout impact. Same creation-order contract as the
 * scrims: after the background, before the corner widgets. */
static lv_obj_t * create_focus_band(void)
{
    const int w     = lv_disp_get_hor_res(lv_disp_get_default());
    const int half  = 55;            /* total band 110 px */
    const int top_y = 58;            /* card row spans y=51..187 */
    const uint8_t peak = 90;         /* opacity at the centre seam (~35 %) */

    lv_obj_t * up = lv_obj_create(ui_container);
    lv_obj_remove_style_all(up);
    lv_obj_set_size(up, w, half);
    lv_obj_set_pos(up, 0, top_y);
    lv_obj_set_style_bg_opa(up, LV_OPA_COVER, 0);
    lv_obj_set_style_bg_color(up, lv_color_black(), 0);
    lv_obj_set_style_bg_grad_color(up, lv_color_black(), 0);
    lv_obj_set_style_bg_main_opa(up, LV_OPA_TRANSP, 0);
    lv_obj_set_style_bg_grad_opa(up, peak, 0);
    lv_obj_set_style_bg_grad_dir(up, LV_GRAD_DIR_VER, 0);
    lv_obj_clear_flag(up, LV_OBJ_FLAG_CLICKABLE | LV_OBJ_FLAG_SCROLLABLE);

    lv_obj_t * dn = lv_obj_create(ui_container);
    lv_obj_remove_style_all(dn);
    lv_obj_set_size(dn, w, half);
    lv_obj_set_pos(dn, 0, top_y + half);
    lv_obj_set_style_bg_opa(dn, LV_OPA_COVER, 0);
    lv_obj_set_style_bg_color(dn, lv_color_black(), 0);
    lv_obj_set_style_bg_grad_color(dn, lv_color_black(), 0);
    lv_obj_set_style_bg_main_opa(dn, peak, 0);
    lv_obj_set_style_bg_grad_opa(dn, LV_OPA_TRANSP, 0);
    lv_obj_set_style_bg_grad_dir(dn, LV_GRAD_DIR_VER, 0);
    lv_obj_clear_flag(dn, LV_OBJ_FLAG_CLICKABLE | LV_OBJ_FLAG_SCROLLABLE);
    return up;
}

static void to_uppercase(char * str)
{
    while(*str) {
        *str = toupper((unsigned char)*str);
        str++;
    }
}

static void str_replace_all(char * str, char old_char, char new_char)
{
    int i = 0;

    while(str[i] != '\0') {
        if(str[i] == old_char) {
            str[i] = new_char;
        }
        i++;
    }
}

static void load_menu_config(struct pgs_menu_config * config)
{
    char * content = read_text_file(pgs_menu_config_path());

    memset(config, 0, sizeof(*config));
    lv_snprintf(config->language, sizeof(config->language), "%s", PGS_MENU_DEFAULT_LANGUAGE);
    if(content == NULL) {
        return;
    }

    cJSON * root = cJSON_Parse(content);
    if(root != NULL) {
        cJSON * cjson_language = cJSON_GetObjectItemCaseSensitive(root, "language");
        cJSON * cjson_current  = cJSON_GetObjectItemCaseSensitive(root, "current");

        if(cJSON_IsString(cjson_language) && cjson_language->valuestring[0] != '\0') {
            lv_snprintf(config->language, sizeof(config->language), "%s", cjson_language->valuestring);
        }
        if(cJSON_IsString(cjson_current) && cjson_current->valuestring[0] != '\0') {
            lv_snprintf(config->current, sizeof(config->current), "%s", cjson_current->valuestring);
        }

        cJSON_Delete(root);
    }

    free(content);
}

static bool save_menu_config(const struct pgs_menu_config * config)
{
    bool result    = false;
    cJSON * root   = cJSON_CreateObject();
    cJSON * item   = NULL;
    char * content = NULL;

    if(root == NULL) {
        return false;
    }

    item = cJSON_CreateString(config->language);
    if(item == NULL) {
        goto exit;
    }
    cJSON_AddItemToObject(root, "language", item);

    item = cJSON_CreateString(config->current);
    if(item == NULL) {
        goto exit;
    }
    cJSON_AddItemToObject(root, "current", item);

    content = cJSON_Print(root);
    if(content == NULL) {
        goto exit;
    }

    result = write_text_file(pgs_menu_config_path(), content);

exit:
    if(content != NULL) {
        cJSON_free(content);
    }
    cJSON_Delete(root);
    return result;
}

static void free_app_meta(struct pgs_app_meta * app)
{
    if(app == NULL) {
        return;
    }

    free(app->name);
    free(app->version);
    free(app->author);
}

static void free_app_item(struct pgs_app_item * app)
{
    if(app == NULL) {
        return;
    }

    free(app->id);
    free(app->path);
    free_app_meta(&app->meta);
}

static int compare_app_item(const void * lhs, const void * rhs)
{
    const struct pgs_app_item * app_lhs = lhs;
    const struct pgs_app_item * app_rhs = rhs;

    if(app_lhs->meta.index != app_rhs->meta.index) {
        return app_lhs->meta.index - app_rhs->meta.index;
    }

    return strcmp(app_lhs->id, app_rhs->id);
}

static bool load_app_meta(const char * path, const char * language, struct pgs_app_meta * app)
{
    char info_path[PATH_MAX];
    char * content      = NULL;
    char * display_name = NULL;
    char * version      = NULL;
    char * author       = NULL;
    cJSON * root        = NULL;

    memset(app, 0, sizeof(*app));

    lv_snprintf(info_path, sizeof(info_path), "%s/info.json", path);
    content = read_text_file(info_path);
    if(content == NULL) {
        return false;
    }

    root = cJSON_Parse(content);
    if(root == NULL) {
        free(content);
        return false;
    }

    cJSON * cjson_name    = cJSON_GetObjectItemCaseSensitive(root, "name");
    cJSON * cjson_display = cJSON_GetObjectItemCaseSensitive(cjson_name, language);
    cJSON * cjson_version = cJSON_GetObjectItemCaseSensitive(root, "version");
    cJSON * cjson_author  = cJSON_GetObjectItemCaseSensitive(root, "author");
    cJSON * cjson_index   = cJSON_GetObjectItemCaseSensitive(root, "index");

    if(!cJSON_IsObject(cjson_name) || !cJSON_IsString(cjson_display) || cjson_display->valuestring[0] == '\0' ||
       !cJSON_IsString(cjson_version) || cjson_version->valuestring[0] == '\0' || !cJSON_IsString(cjson_author) ||
       cjson_author->valuestring[0] == '\0' || !cJSON_IsNumber(cjson_index)) {
        cJSON_Delete(root);
        free(content);
        return false;
    }

    display_name = strdup(cjson_display->valuestring);
    version      = strdup(cjson_version->valuestring);
    author       = strdup(cjson_author->valuestring);
    if(display_name == NULL || version == NULL || author == NULL) {
        free(display_name);
        free(version);
        free(author);
        cJSON_Delete(root);
        free(content);
        return false;
    }

    app->name    = display_name;
    app->version = version;
    app->author  = author;
    app->index   = cjson_index->valueint;

    cJSON_Delete(root);

    free(content);
    return true;
}

static bool load_app_item(const char * path, const char * dir_name, const char * language, struct pgs_app_item * app)
{
    memset(app, 0, sizeof(*app));

    app->id   = strdup(dir_name);
    app->path = strdup(path);
    if(app->id == NULL || app->path == NULL) {
        free_app_item(app);
        return false;
    }

    if(!load_app_meta(path, language, &app->meta)) {
        free_app_item(app);
        return false;
    }

    return true;
}

/* Press-feedback scale animation: drives transform_scale_x/y on the button.
 * The value space is LV_SCALE_NONE=256 scaled (same units as card_look). */
static void press_anim_exec(void * var, int32_t v)
{
    lv_obj_t * btn = var;
    lv_obj_set_style_transform_scale_x(btn, v, 0);
    lv_obj_set_style_transform_scale_y(btn, v, 0);
}

static void apps_event_cb(lv_event_t * event)
{
    // lv_obj_t * current_btn = lv_event_get_current_target(event);
    lv_event_code_t code = lv_event_get_code(event);

    if(code == LV_EVENT_FOCUSED) {
        lv_obj_t * btn = lv_event_get_current_target(event);
        if(!menu_ui_ready) return;   /* registration-time auto-focus, see above */

        /* One timeline drives the row scroll and both cards' scale/opacity
         * (see selection_start); the app name runs its own matching fade
         * transition (app_name_switch) on the same 240 ms clock. */
        struct pgs_application * app = lv_event_get_user_data(event);
        selection_start(ui_container_apps, g_sel.to_btn, btn);
        app_name_switch(app->name);
        lv_label_set_text(ui_label_app_sub, app->subtitle != NULL ? app->subtitle : "");
        /* Position cue: dot of the newly selected card (index in the visual
         * row order == registration order, buttons were reordered to match). */
        uint32_t idx = 0;
        for(uint32_t i = 0; i < lv_obj_get_child_cnt(ui_container_apps) && i < POS_DOT_MAX; i++) {
            if(lv_obj_get_child(ui_container_apps, i) == btn) {
                idx = i;
                break;
            }
        }
        pos_dots_update(idx);
    } else if(code == LV_EVENT_PRESSED) {
        /* Press feedback: shrink the selected card slightly while held.
         * Only react if this button is the current selection - pressing a
         * neighbor would fight the selection timeline's scale animation. */
        lv_obj_t * btn = lv_event_get_current_target(event);
        if(!menu_ui_ready || btn != g_sel.to_btn) return;

        /* Kill any running spring-back from a previous press. */
        lv_anim_del(btn, press_anim_exec);

        lv_anim_t a;
        lv_anim_init(&a);
        lv_anim_set_var(&a, btn);
        lv_anim_set_exec_cb(&a, press_anim_exec);
        lv_anim_set_values(&a, CARD_SCALE_SELECTED, PRESS_SCALE);
        lv_anim_set_time(&a, PRESS_MS);
        lv_anim_set_path_cb(&a, lv_anim_path_linear);
        lv_anim_start(&a);
    } else if(code == LV_EVENT_RELEASED || code == LV_EVENT_PRESS_LOST) {
        /* Spring back to the selected size. */
        lv_obj_t * btn = lv_event_get_current_target(event);
        if(!menu_ui_ready || btn != g_sel.to_btn) return;

        lv_anim_del(btn, press_anim_exec);

        lv_anim_t a;
        lv_anim_init(&a);
        lv_anim_set_var(&a, btn);
        lv_anim_set_exec_cb(&a, press_anim_exec);
        lv_anim_set_values(&a, PRESS_SCALE, CARD_SCALE_SELECTED);
        lv_anim_set_time(&a, SPRING_MS);
        /* ease-out cubic for a soft landing */
        lv_anim_set_path_cb(&a, lv_anim_path_ease_out);
        lv_anim_start(&a);
    } else if(code == LV_EVENT_CLICKED) {
        struct pgs_application * app = lv_event_get_user_data(event);

        lv_snprintf(global_config.current, sizeof(global_config.current), "%s", app->id);
        save_menu_config(&global_config);

#if (defined(PC_SIM) && PC_SIM)
        /* PC simulator: no app processes exist - only remember the
         * selection instead of suspending and handing over via D-Bus. */
        printf("sim: app \"%s\" (%s) selected - handover skipped on the PC simulator\n",
               app->name, app->id);
        fflush(stdout);
#else
        char dbus_name[128] = {0};
        char dbus_path[128] = {0};

        lv_snprintf(dbus_name, sizeof(dbus_name), PGS_DBUS_NAME_PREFIX "%s", app->id);
        lv_snprintf(dbus_path, sizeof(dbus_path), PGS_DBUS_PATH_PREFIX "%s", app->id);

        /* Fade the visible menu before releasing DRM. Boot-time auto-launch
         * has no menu frame to fade and must not flash the desktop. */
        pgs_transition_fade_out(PGS_TRANSITION_MS);
        pgs_lvgl_suspend();
        /* wake up app, then kill */
        pgs_dbus_method_call(dbus_name, dbus_path, 1, getpid());
        while(1) {
            /* wait for kill */
            sleep(1);
        }
#endif
    } else if(code == LV_EVENT_KEY) {
        lv_group_t * g   = lv_indev_get_group(lv_indev_active());
        uint32_t keycode = lv_indev_get_key(lv_indev_active());

        if(g == NULL) return;

        switch(keycode) {
            case LV_KEY_RIGHT:
                lv_group_set_editing(g, false);
                lv_group_focus_next(g);
                break;
            case LV_KEY_LEFT:
                lv_group_set_editing(g, false);
                lv_group_focus_prev(g);
                break;
            default:
                if(ui_key_cb) {
                    ui_key_cb(keycode);
                }
                break;
        }
    }
}

/* Shutdown guard: during lv_deinit() (window close / timeout exit) the app
 * buttons are removed from the group one by one, and each removal fires a
 * FOCUSED event on the next focused button. The widgets that handler uses
 * (the label, the card row) may already be destroyed by then - a
 * use-after-free caught by ASan at exit. Clearing the ready flag from the
 * label's own delete event makes every later event bail out early. */
static void ui_label_delete_cb(lv_event_t * e)
{
    (void)e;
    menu_ui_ready = false;
    /* Kill the breathing timer before the button it drives is destroyed. */
    breath_stop();
}

static void apps_register(const struct pgs_app_item * item)
{
    struct pgs_application * app = lv_malloc(sizeof(struct pgs_application));

    if(!app) {
        perror("apps_register");
        return;
    }

    app->id       = strdup(item->id);
    app->name     = strdup(item->meta.name);
    app->path     = strdup(item->path);
    /* Subtitle: "author · version" - load_app_meta() guarantees both fields
     * are non-empty, so the combined string always renders. */
    {
        char sub_buf[128];
        lv_snprintf(sub_buf, sizeof(sub_buf), "%s \xC2\xB7 %s", item->meta.author, item->meta.version);
        app->subtitle = strdup(sub_buf);
    }
    if(!app->id || !app->name || !app->path || !app->subtitle) {
        perror("apps_register");
        return;
    }

    // to_uppercase(app->name);

    lv_snprintf(icon_path, sizeof(icon_path), "%s/icon.png", app->path);

    pgs_dlist_init(&(app->list));

    app->button = lv_button_create(ui_container_apps);
    lv_obj_remove_style_all(app->button);
    /* FOCUSED carries the app struct: the handler reads both name and
     * subtitle (stable pointers double as the transition's compare keys). */
    lv_obj_add_event_cb(app->button, apps_event_cb, LV_EVENT_FOCUSED, app);
    lv_obj_add_event_cb(app->button, apps_event_cb, LV_EVENT_CLICKED, app);
    lv_obj_add_event_cb(app->button, apps_event_cb, LV_EVENT_KEY, NULL);
    /* Press feedback: shrink the card while held, spring it back on release.
     * Only the selected card reacts (a neighbor press would fight the
     * selection timeline's scale animation). */
    lv_obj_add_event_cb(app->button, apps_event_cb, LV_EVENT_PRESSED, app);
    lv_obj_add_event_cb(app->button, apps_event_cb, LV_EVENT_RELEASED, app);
    lv_obj_add_event_cb(app->button, apps_event_cb, LV_EVENT_PRESS_LOST, app);
    lv_obj_set_size(app->button, 96, 96);
    /* Rounded backing plate: the icon PNGs are 96x96 RGBA with ~48..82%
     * transparent pixels (rounded-corner artwork), so without a plate the
     * background video shines straight through the icon's own transparent
     * areas and each card looks independently cut out. A dark, slightly
     * transparent rounded square (same 96 px footprint, radius matched to
     * the icon artwork) gives every card a unified base. card_look()'s
     * whole-object opacity fades the plate together with the icon. */
    lv_obj_set_style_bg_color(app->button, lv_color_hex(0x101418), LV_PART_MAIN);
    lv_obj_set_style_bg_opa(app->button, 166, LV_PART_MAIN);   /* ~65% */
    lv_obj_set_style_radius(app->button, 20, LV_PART_MAIN);
    lv_obj_set_style_border_width(app->button, 0, LV_PART_MAIN);
    lv_obj_set_style_shadow_width(app->button, 0, LV_PART_MAIN);
    /* selection_start() owns the row scroll - LVGL's focus auto-scroll would
     * fight it. */
    lv_obj_clear_flag(app->button, LV_OBJ_FLAG_SCROLL_ON_FOCUS);

    /* Cards start in the neighbor look; selection_start() animates the
     * outgoing/incoming pair whenever the focus moves. */
    card_look(app->button, false);

    LV_IMG_DECLARE(icon_app);

    app->icon                       = lv_image_create(app->button);
    const lv_image_dsc_t * icon_dyn = pgs_libpng_decode(icon_path);
    if(icon_dyn) {
        lv_image_set_src(app->icon, icon_dyn);
    } else {
        lv_image_set_src(app->icon, &icon_app);
    }

    lv_obj_align(app->icon, LV_ALIGN_CENTER, 0, 0);

    lv_group_add_obj(ui_group, app->button);

    pgs_dlist_insert_before(&global_list, &(app->list));

    printf("Found application %s(%s)\n", app->id, app->name);
}

lv_obj_t * pgs_apps_menu_init(lv_obj_t * obj, lv_group_t * group, void (*key_cb)(uint32_t keycode))
{
    pgs_dlist_init(&global_list);

    ui_group  = group;
    ui_key_cb = key_cb;

    ui_container = lv_obj_create(obj);
    lv_obj_remove_style_all(ui_container);
    lv_obj_set_width(ui_container, lv_disp_get_hor_res(lv_disp_get_default()));
    lv_obj_set_height(ui_container, lv_disp_get_ver_res(lv_disp_get_default()));
    lv_obj_set_align(ui_container, LV_ALIGN_CENTER);
    lv_obj_set_style_bg_color(ui_container, lv_color_black(), 0);
    lv_obj_set_style_bg_opa(ui_container, LV_OPA_COVER, 0);
    lv_obj_clear_flag(ui_container, LV_OBJ_FLAG_CLICKABLE | LV_OBJ_FLAG_SCROLLABLE);

    /* Background: the looping aurora gradient video, decoded by LVGL's ffmpeg
     * player (LV_USE_FFMPEG). The old static img_bg background was removed;
     * when the clip is missing (or ffmpeg is disabled in this build) the
     * plain-black container shows instead. */
    create_video_background();

    int screen_h = lv_disp_get_ver_res(lv_disp_get_default());

    create_top_scrim();
    create_bottom_scrim();
    create_focus_band();

    /* Top/bottom gradient dividers (divider_<W>.png, 5 px tall by design):
     * the watch housing overlaps the outermost screen rows, so a 3 px bar
     * flush to the edge read as a clipped stub. The thicker 5 px bar keeps
     * a solid core after the bezel overlap; the bottom one is inset by its
     * own height so all rows stay on screen. */
    char divider_name[64];
    lv_snprintf(divider_name, sizeof(divider_name), "divider_%d.png",
                lv_disp_get_hor_res(lv_disp_get_default()));
    create_menu_image(divider_name, 0, 0);
    create_menu_image(divider_name, 0, screen_h - 5);

    /* App name with a 1 px pseudo outline: four black copies offset by
     * 1 px (left/right/up/down), then the white foreground on top. This
     * LVGL 9.2 build has no native label outline; app_name_set_text()
     * refreshes the whole stack. Created before the card row so the
     * outlines sit above the background/scrim but under the cards. */
    for(int i = 0; i < OUTLINE_COUNT; i++) {
        lv_obj_t * ol = lv_label_create(ui_container);
        /* Same content box as the foreground label: all copies share the
         * anchor (TOP_MID + x/y offset) so they stay centered together. */
        lv_obj_set_width(ol, LV_SIZE_CONTENT);
        lv_obj_set_height(ol, LV_SIZE_CONTENT);
        lv_obj_set_x(ol, OUTLINE_DX[i]);
        lv_obj_set_y(ol, APP_NAME_Y + OUTLINE_DY[i]);
        lv_obj_set_align(ol, LV_ALIGN_TOP_MID);
        lv_label_set_text(ol, "???");
        lv_obj_set_style_text_color(ol, lv_color_black(), 0);
        lv_obj_set_style_text_align(ol, LV_TEXT_ALIGN_CENTER, 0);
        lv_obj_set_style_text_font(ol, base_font_20, 0);
        ui_label_app_outline[i] = ol;
    }

    /* Foreground label (created last -> on top): white, crisp. */
    ui_label_app = lv_label_create(ui_container);
    lv_obj_set_width(ui_label_app, LV_SIZE_CONTENT);
    lv_obj_set_height(ui_label_app, LV_SIZE_CONTENT);
    lv_obj_set_x(ui_label_app, 0);
    lv_obj_set_y(ui_label_app, APP_NAME_Y);
    lv_obj_set_align(ui_label_app, LV_ALIGN_TOP_MID);
    lv_label_set_text(ui_label_app, "???");
    lv_obj_set_style_text_color(ui_label_app, lv_color_hex(0xffffff), LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_set_style_text_align(ui_label_app, LV_TEXT_ALIGN_CENTER, LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_set_style_text_font(ui_label_app, base_font_20, LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_add_event_cb(ui_label_app, ui_label_delete_cb, LV_EVENT_DELETE, NULL);

    /* Subtitle line ("author · version"): secondary info, parked in the
     * bottom-left corner (swapped with the network status, which moved to
     * the top-right) - inside the bottom scrim band, clear of the centred
     * app name and the bottom-right key hint bar. */
    ui_label_app_sub = lv_label_create(ui_container);
    lv_obj_set_width(ui_label_app_sub, LV_SIZE_CONTENT);
    lv_obj_set_height(ui_label_app_sub, LV_SIZE_CONTENT);
    lv_obj_align(ui_label_app_sub, LV_ALIGN_BOTTOM_LEFT, 8, -10);
    lv_label_set_text(ui_label_app_sub, "");
    lv_obj_set_style_text_color(ui_label_app_sub, lv_color_hex(0xd8d8d8), LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_set_style_text_opa(ui_label_app_sub, LV_OPA_80, LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_set_style_text_align(ui_label_app_sub, LV_TEXT_ALIGN_RIGHT, LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_set_style_text_font(ui_label_app_sub, base_font_14, LV_PART_MAIN | LV_STATE_DEFAULT);

    /* Brand lockup, top-left corner - flat typographic treatment. The
     * earlier round "E" monogram badge read as clipart at this size, so
     * instead: a slim 3 px vertical accent bar, then the tracked-out
     * "ESCREEN" wordmark and a dimmer "1.91\"" spec tag. Bar colours are
     * sampled from the live aurora ribbons (dusty azure #6f9fe8 echoing
     * the blue band, dusty rose #c07098 echoing the magenta band) so the
     * chrome sits in the scene's palette instead of fighting it. All three
     * pieces are baseline-locked below, after layout. */
    lv_obj_t * accent = lv_obj_create(ui_container);
    lv_obj_remove_style_all(accent);
    lv_obj_set_size(accent, 3, 16);
    lv_obj_set_pos(accent, 8, 5);
    lv_obj_set_style_radius(accent, LV_RADIUS_CIRCLE, 0);
    lv_obj_set_style_bg_color(accent, lv_color_hex(0x6f9fe8), 0);   /* dusty azure top */
    lv_obj_set_style_bg_grad_color(accent, lv_color_hex(0xc07098), 0); /* dusty rose bottom */
    lv_obj_set_style_bg_grad_dir(accent, LV_GRAD_DIR_VER, 0);
    lv_obj_set_style_bg_opa(accent, LV_OPA_90, 0);
    lv_obj_clear_flag(accent, LV_OBJ_FLAG_CLICKABLE | LV_OBJ_FLAG_SCROLLABLE);

    ui_label_model = lv_label_create(ui_container);
    lv_obj_set_width(ui_label_model, LV_SIZE_CONTENT);
    lv_obj_set_height(ui_label_model, LV_SIZE_CONTENT);
    lv_obj_align_to(ui_label_model, accent, LV_ALIGN_OUT_RIGHT_MID, 6, 0);
    lv_label_set_text(ui_label_model, "ESCREEN");
    lv_obj_set_style_text_color(ui_label_model, lv_color_hex(0xe8eaf2), 0);
    lv_obj_set_style_text_opa(ui_label_model, LV_OPA_90, 0);
    lv_obj_set_style_text_font(ui_label_model, base_font_14, 0);
    lv_obj_set_style_text_letter_space(ui_label_model, 2, 0);
    lv_obj_clear_flag(ui_label_model, LV_OBJ_FLAG_CLICKABLE | LV_OBJ_FLAG_SCROLLABLE);

    /* Spec tag: right of the wordmark with a wide gap, dimmer colour -
     * reads as metadata, not part of the brand name. */
    lv_obj_t * spec = lv_label_create(ui_container);
    lv_obj_set_width(spec, LV_SIZE_CONTENT);
    lv_obj_set_height(spec, LV_SIZE_CONTENT);
    lv_label_set_text(spec, "1.91\"");
    lv_obj_set_style_text_color(spec, lv_color_hex(0xb4b4c0), 0);
    lv_obj_set_style_text_opa(spec, LV_OPA_60, 0);
    lv_obj_set_style_text_font(spec, base_font_14, 0);
    lv_obj_clear_flag(spec, LV_OBJ_FLAG_CLICKABLE | LV_OBJ_FLAG_SCROLLABLE);

    /* Baseline lock: align_to's OUT_RIGHT_MID left the spec a pixel or two
     * off the wordmark's line (different glyph ink boxes inside equal-size
     * content boxes). Measure both after layout and pin the spec to the
     * wordmark's exact y - guaranteed same line - and the accent bar to the
     * wordmark's mid-line as well. */
    lv_obj_update_layout(ui_container);
    lv_obj_set_x(spec, lv_obj_get_x(ui_label_model) + lv_obj_get_width(ui_label_model) + 12);
    lv_obj_set_y(spec, lv_obj_get_y(ui_label_model));
    lv_obj_set_y(accent, lv_obj_get_y(ui_label_model) +
                      (lv_obj_get_height(ui_label_model) - 16) / 2);

    /* Key-hint bar, bottom-right corner: "< > 切换  Enter 启动". Items are
     * laid out right-to-left as flat children of the container (this lvgl
     * branch has no flex layout for plain objects). Key glyphs get a tinted
     * rounded keycap (r=4); the launch key shows the literal text "Enter"
     * (no drawn return glyph - OPPOSans has no U+21B5/U+23CE, and a hand-drawn
     * ⏎ kept colliding with the caption). Captions are plain text. Glyphs
     * '<' '>': OPPOSans-M has no U+25C0/25B6/2190/2192 glyph (verified with
     * fontTools); 'E','n','t','r','e' are plain Latin, present in the font.
     *
     * Semantics are the real menu bindings (apps_event_cb): LEFT/RIGHT move
     * the selection, ENTER (LV_KEY_ENTER -> LV_EVENT_CLICKED -> app handover
     * via D-Bus) launches. All keycaps are regular table entries - an earlier
     * version appended the return keycap after the loop on a stale cursor,
     * which collided with the "切换" caption. */
    struct hint_item {  /* kind: 0 = keycap + text (glyph or "Enter"), 2 = plain text/gap */
        int      kind;
        const char * txt;
        int32_t  w;   /* slot width; CJK glyph 14 px at 14 px font */
    };
    static const struct hint_item hint_items[] = {
        { 0, "<", 13 },                             /* keycap  LEFT  */
        { 0, ">", 13 },                             /* keycap  RIGHT */
        { 2, "\xE5\x88\x87\xE6\x8D\xA2", 30 },      /* 切换 (switch)    */
        { 2, NULL, 12 },                            /* group gap */
        { 0, "Enter", 44 },                         /* keycap  ENTER text */
        { 2, "\xE5\x90\xAF\xE5\x8A\xA8", 30 },      /* 启动 (launch)  */
    };
    const int n_hint_items = (int) (sizeof(hint_items) / sizeof(hint_items[0]));
    const int32_t hint_gap = 2;      /* between neighbouring slots */
    const int32_t hint_y  = 240 - 10 - 18;  /* 18 px tall slots, 10 px bottom margin */
    int32_t hx = 536 - 10;           /* right edge with 10 px margin */
    for (int hi = n_hint_items - 1; hi >= 0; hi--) {
        int32_t w = hint_items[hi].w;
        if (hint_items[hi].kind == 2) {
            /* Plain text or group gap. Place first, then advance the cursor,
             * so every item consumes exactly its own slot and neighbours
             * never overlap (the previous early-subtract made the '<'/'>'
             * caps land on top of the 切换 text). */
            if (hint_items[hi].txt) {
                lv_obj_t * t = lv_label_create(ui_container);
                lv_label_set_text(t, hint_items[hi].txt);
                lv_obj_set_size(t, w, 18);
                lv_obj_set_pos(t, hx - w, hint_y);
                lv_obj_set_style_text_color(t, lv_color_hex(0xd8d8d8), 0);
                lv_obj_set_style_text_opa(t, LV_OPA_90, 0);
                lv_obj_set_style_text_font(t, base_font_14, 0);
                lv_obj_clear_flag(t, LV_OBJ_FLAG_SCROLLABLE);
            }
            hx -= w + hint_gap;
        } else {
            /* Keycap: tinted rounded plate carrying its label text. '<' and
             * '>' are single glyphs; the launch key reads "Enter". Widths
             * come from the table (44 px fits the 5 Latin chars + padding). */
            lv_obj_t * cap = lv_obj_create(ui_container);
            lv_obj_set_size(cap, w, 18);
            lv_obj_set_pos(cap, hx - w, hint_y);
            lv_obj_set_style_bg_color(cap, lv_color_hex(0x2a3238), 0);
            lv_obj_set_style_bg_opa(cap, LV_OPA_70, 0);
            lv_obj_set_style_radius(cap, 4, 0);
            lv_obj_set_style_border_width(cap, 0, 0);
            lv_obj_set_style_pad_all(cap, 0, 0);
            lv_obj_clear_flag(cap, LV_OBJ_FLAG_SCROLLABLE);
            lv_obj_t * l = lv_label_create(cap);
            lv_label_set_text(l, hint_items[hi].txt);
            lv_obj_center(l);
            lv_obj_set_style_text_color(l, lv_color_hex(0xe8e8e8), 0);
            lv_obj_set_style_text_font(l, base_font_14, 0);
            hx -= w + hint_gap;
        }
    }

    /* Network status, top-right corner. One line, right-anchored chain:
     *   [accent bar] [wifi "SSID · IP"] [wifi glyph]  [accent bar]
     *   [wired "IP"] [wired glyph]
     * Each entry leads its own 3x16 vertical gradient bar (azure->rose,
     * mirroring the ESCREEN lockup). A present-but-unlinked NIC hides its
     * texts and shows a red bar with the struck-through wifi glyph (wifi
     * side); an absent NIC hides the whole slot - net_refresh drives all
     * of this from a hardware scan.
     * Positioning: everything is align-based (plain lv_obj_align for the
     * right-anchored glyphs + lv_obj_align_to OUT_LEFT_MID chains for the
     * following elements); the underline's width is driven by net_refresh
     * from measured label widths (LV_SIZE_CONTENT does not account for
     * align-offset children in this branch). No set_x/y afterwards -
     * align is sticky in this LVGL fork, see repo notes. */
    lv_obj_t * nl = lv_label_create(ui_container);
    lv_obj_set_size(nl, LV_SIZE_CONTENT, LV_SIZE_CONTENT);
    lv_label_set_text(nl, "");
    lv_obj_set_style_text_color(nl, lv_color_hex(0xccd0da), 0);
    lv_obj_set_style_text_opa(nl, LV_OPA_90, 0);
    lv_obj_set_style_text_font(nl, base_font_14, 0);
    lv_obj_set_style_text_letter_space(nl, 0, 0);
    lv_obj_clear_flag(nl, LV_OBJ_FLAG_CLICKABLE | LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_add_flag(nl, LV_OBJ_FLAG_HIDDEN);
    ui_net_label_wired = nl;

    lv_obj_t * nlw = lv_label_create(ui_container);
    lv_obj_set_size(nlw, LV_SIZE_CONTENT, LV_SIZE_CONTENT);
    lv_label_set_text(nlw, "");
    lv_obj_set_style_text_color(nlw, lv_color_hex(0xccd0da), 0);
    lv_obj_set_style_text_opa(nlw, LV_OPA_90, 0);
    lv_obj_set_style_text_font(nlw, base_font_14, 0);
    lv_obj_set_style_text_letter_space(nlw, 0, 0);
    lv_obj_clear_flag(nlw, LV_OBJ_FLAG_CLICKABLE | LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_add_flag(nlw, LV_OBJ_FLAG_HIDDEN);
    ui_net_label_wifi = nlw;

    lv_obj_t * ni = lv_image_create(ui_container);
    lv_obj_set_size(ni, NET_ICON_SIZE, NET_ICON_SIZE);
    lv_image_set_scale(ni, 256);              /* source is 18px: 1:1 */
    lv_image_set_src(ni, &g_net_icon_eth);
    lv_obj_clear_flag(ni, LV_OBJ_FLAG_CLICKABLE | LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_add_flag(ni, LV_OBJ_FLAG_HIDDEN);
    ui_net_icon_wired = ni;

    lv_obj_t * niw = lv_image_create(ui_container);
    lv_obj_set_size(niw, NET_ICON_SIZE, NET_ICON_SIZE);
    lv_image_set_scale(niw, 256);
    lv_image_set_src(niw, &g_net_icon_wifi);
    lv_obj_clear_flag(niw, LV_OBJ_FLAG_CLICKABLE | LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_add_flag(niw, LV_OBJ_FLAG_HIDDEN);
    ui_net_icon_wifi = niw;

    /* Per-entry accent bars - slim vertical bars identical to the ESCREEN
     * lockup (3x16, rounded, azure top -> rose bottom, opa 90), so the
     * status line shares one design language with the brand corner. The
     * wifi entry and the wired entry each lead their own bar; x anchors
     * are driven by net_refresh (left of each visible entry's label). */
    ui_net_bar_wifi = create_net_accent_bar(ui_container);
    ui_net_bar_wired = create_net_accent_bar(ui_container);

    net_refresh();   /* fills entries, lays out the chain */
    lv_timer_create(net_timer_cb, NETREFRESH_MS, NULL);


    ui_container_apps = lv_obj_create(ui_container);
    lv_obj_set_width(ui_container_apps, 536);
    /* Row geometry (screen 536x240):
     *   the row is a scrollable container, so it clips its children to its
     *   own area. The selected card is scaled to ~104 px and lifted 12 px,
     *   occupying y=55..159 - a 96 px tall row would clip its top. So the
     *   row is made 136 px tall (y=51..187) with symmetric 20 px padding:
     *   the 96 px cards still center on y=119 (51+20+48) and the enlarged
     *   card has room to overflow without being cut. */
    lv_obj_set_height(ui_container_apps, 136);
    lv_obj_set_scrollbar_mode(ui_container_apps, LV_SCROLLBAR_MODE_OFF);
    /* clip_corner only rounds corners; it does NOT stop the scroll container
     * from clipping children - the taller row above (136 px + 20 px padding)
     * is what actually keeps the enlarged selected card whole. This stays
     * false purely so no corner shape is drawn around the row. */
    lv_obj_set_style_clip_corner(ui_container_apps, false, LV_PART_MAIN);
    /* No scroll snap: the selection timeline (selection_start) already lands
     * on the exact centering offset, and LVGL's snap-to-center would then
     * re-scroll ("rubber-band") away from it after every scroll end. */
    lv_obj_set_style_bg_opa(ui_container_apps, LV_OPA_0, LV_PART_MAIN);
    lv_obj_set_style_bg_color(ui_container_apps, lv_color_black(), LV_PART_MAIN);
    lv_obj_set_style_border_width(ui_container_apps, 0, LV_PART_MAIN);
    lv_obj_set_style_pad_column(ui_container_apps, 48, LV_PART_MAIN);
    /* Half-a-card side padding: without it the scroll range ends before the
     * first/last card can reach the row center, so selecting an edge card
     * would scale it in place without ever sliding it to the middle. */
    lv_obj_set_style_pad_left(ui_container_apps, (536 - 96) / 2, LV_PART_MAIN);
    lv_obj_set_style_pad_right(ui_container_apps, (536 - 96) / 2, LV_PART_MAIN);
    lv_obj_set_style_pad_top(ui_container_apps, 20, LV_PART_MAIN);
    lv_obj_set_style_pad_bottom(ui_container_apps, 20, LV_PART_MAIN);
    lv_obj_set_x(ui_container_apps, 0);
    lv_obj_set_y(ui_container_apps, 51);
    lv_obj_set_flex_flow(ui_container_apps, LV_FLEX_FLOW_ROW);
    /* START, not CENTER: a centered flex row puts overflowed children at
     * negative x, and LVGL clamps scroll targets there to zero - the row
     * could then never be scrolled to bring a left-side card to the
     * center. With START everything has x >= 0 and scrolling is always
     * expressible; the initial view is centered by scroll_to_view() below. */
    lv_obj_set_flex_align(ui_container_apps, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);

    bool jump                  = false;
    struct pgs_app_item * apps = NULL;
    size_t app_count           = 0;

    load_menu_config(&global_config);
    lv_snprintf(full_name, sizeof(full_name), "%s", global_config.current);

    DIR * dir;
    struct dirent * entry;
    struct stat statbuf;

    dir = opendir(pgs_share_app_path());
    if(dir == NULL) {
        perror("pgs_apps_menu_init");
        return NULL;
    }

    while((entry = readdir(dir)) != NULL) {
        if(strcmp(entry->d_name, ".") == 0 || strcmp(entry->d_name, "..") == 0) {
            continue;
        }

        lv_snprintf(full_path, sizeof(full_path), "%s/%s", pgs_share_app_path(), entry->d_name);

        if(stat(full_path, &statbuf) == 0 && S_ISDIR(statbuf.st_mode)) {
            struct pgs_app_item * resized_apps;

            resized_apps = realloc(apps, sizeof(*apps) * (app_count + 1));
            if(resized_apps == NULL) {
                continue;
            }

            apps = resized_apps;
            if(!load_app_item(full_path, entry->d_name, global_config.language, &apps[app_count])) {
                continue;
            }

            if(strcmp(apps[app_count].id, full_name) == 0) {
                jump = true;
            }

            app_count++;
        }
    }

    closedir(dir);

    if(app_count > 1) {
        qsort(apps, app_count, sizeof(*apps), compare_app_item);
    }

    for(size_t i = 0; i < app_count; i++) {
        apps_register(&apps[i]);
        free_app_item(&apps[i]);
    }
    free(apps);

    if(lv_obj_get_child_cnt(ui_container_apps) == 0) {
        app_name_set_text("???");
        return ui_container;
    }

    uint32_t mid_btn_index = (lv_obj_get_child_cnt(ui_container_apps) - 1) / 2;
    for(uint32_t i = 0; i < mid_btn_index; i++) {
        lv_obj_move_to_index(lv_obj_get_child(ui_container_apps, -1), 0);
    }

    /* Position dots under the carousel, one per card. Creation order is the
     * visual (sorted) row order, so the initial-selection dot lights after
     * the initial focus is set below (mid_btn_index). */
    pos_dots_create(lv_obj_get_child_cnt(ui_container_apps));
    lv_obj_t * mid_btn = lv_obj_get_child(ui_container_apps, mid_btn_index);
    /* Center the initial selection (scroll_to_view() would only scroll it
     * into view, not to the middle of the row). */
    lv_obj_update_layout(ui_container_apps);
    lv_obj_scroll_to_x(ui_container_apps,
                       scroll_centering(ui_container_apps, mid_btn), LV_ANIM_OFF);

    /* Put the keyboard focus on the initial selection (the FOCUSED event is
     * ignored while menu_ui_ready is still false), then settle the visuals
     * into the selected look - no transition. */
    lv_group_focus_obj(mid_btn);
    card_look(mid_btn, true);
    g_sel.to_btn = mid_btn;
    menu_ui_ready = true;
    pos_dots_update(mid_btn_index);

    struct pgs_application * app = PGS_DLIST_ENTRY_FIRST(&global_list, struct pgs_application, list);
    app_name_set_text(app->name);
    lv_label_set_text(ui_label_app_sub, app->subtitle);

#if !(defined(PC_SIM) && PC_SIM)
    /* PC simulator: skip the auto handover to a saved app. On target this
     * resumes the app process via D-Bus and suspends the menu; on PC there
     * is no app process (and tearing the SDL display down here crashes),
     * so just show the menu. */
    if(jump) {
        char dbus_name[128] = {0};
        char dbus_path[128] = {0};

        lv_snprintf(dbus_name, sizeof(dbus_name), PGS_DBUS_NAME_PREFIX "%s", full_name);
        lv_snprintf(dbus_path, sizeof(dbus_path), PGS_DBUS_PATH_PREFIX "%s", full_name);

        pgs_lvgl_suspend();
        /* wake up app, then kill */
        pgs_dbus_method_call(dbus_name, dbus_path, 1, getpid());
        while(1) {
            /* wait for kill */
            sleep(1);
        }
    }
#endif

    return ui_container;
}
