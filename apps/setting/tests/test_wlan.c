#include "backend/device/wlan.h"
#include "backend/device/wlan_link.h"
#include "settings_model.h"

#include <assert.h>
#include <errno.h>
#include <glib.h>
#include <glib/gstdio.h>
#include <stddef.h>
#include <stdio.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/un.h>
#include <unistd.h>

static settings_model_t m;
static settings_wifi_t * const wifi  = &m.wifi;
static wifi_snapshot_t * const state = &m.wifi.state;
static int server                    = -1, scans, reads;
static struct sockaddr_un monitor;
static socklen_t monitor_size;
static enum { NORMAL, REORDER, REPLACE, REFUSE, TIMEOUT, EMPTY, DISCONNECTED, MALFORMED, MANY, CROWDED } mode;

static void load(settings_data_t * data)
{
    (void)data;
}

static bool stage(settings_data_t * data, setting_id_t key, uint8_t value)
{
    (void)data;
    (void)key;
    (void)value;
    assert(false);
    return false;
}

const settings_backend_t settings_default_backend = {.load = load, .stage = stage, .wifi = &device_wifi_backend};

static void check_parser(void)
{
    wlan_ap_t a, b;
    assert(wlan_parse_ap(&a, "\\xe4\\xb8\\xad\\xe6\\x96\\x87", "[ESS]", 2484, -45));
    assert(!strcmp(a.name, "中文") && wlan_network(&a).channel == 14);
    assert(wlan_parse_ap(&b, "中文", "[ESS]", 2412, -32) && wlan_same(&a, &b));
    assert(wlan_parse_ap(&b, "中文", "[WPA2-PSK-CCMP][ESS]", 2412, -32) && !wlan_same(&a, &b));
    assert(!wlan_parse_ap(&a, "", "[ESS]", 0, 0));
    assert(!wlan_parse_ap(&a, "bad\\x1", "[ESS]", 0, 0));
    assert(!wlan_parse_ap(&a, "123456789012345678901234567890123", "[ESS]", 0, 0));
    assert(wlan_parse_ap(&a, "a\\xff\\n\\x00", "[ESS]", 0, 0));
    assert(!strcmp(a.name, "a???") && !wlan_network(&a).channel);
    assert(wlan_parse_ap(&b, "a???", "[ESS]", 0, 0) && !wlan_same(&a, &b));
    assert(wlan_parse_ap(&a, "lab", "[WPA2-PSK+SAE-CCMP][ESS]", 5180, -42));
    assert(a.security == AP_MIXED && wlan_network(&a).channel == 36);
}

static wifi_update_t hide_selected(wifi_snapshot_t * s, uint32_t elapsed)
{
    (void)elapsed;
    s->visible_count = 1;
    return WIFI_SNAPSHOT;
}

static void check_invisible_slot(void)
{
    /* The mock keeps out-of-range entries in its catalog. Losing the
     * selected row must focus the switch, not activate another AP. */
    const wifi_backend_t provider = {.poll = hide_selected};
    settings_wifi_t w             = {.backend = &provider, .count = 2, .ids = {0, 1}, .cursor = 2, .details = true};
    w.state                       = (wifi_snapshot_t){.enabled       = true,
                                                      .connected     = -1,
                                                      .network_count = 2,
                                                      .visible       = {0, 1},
                                                      .visible_count = 2,
                                                      .observation   = {.status = WLAN_READY, .token = {1, 2}}};
    assert(settings_wifi_tick(&w, 1));
    assert(!w.cursor && !w.details && w.count == 1);
    assert(settings_wifi_input(&w, NAV_ENTER) && !w.details && w.state.failure);
}

static void write_value(const char * path, const char * text)
{
    assert(g_file_set_contents(path, text, -1, NULL));
}

static void start_server(const char * path)
{
    struct sockaddr_un addr = {.sun_family = AF_UNIX};
    assert(strlen(path) < sizeof(addr.sun_path));
    strcpy(addr.sun_path, path);
    server = socket(AF_UNIX, SOCK_DGRAM | SOCK_NONBLOCK, 0);
    assert(server >= 0 && !bind(server, (struct sockaddr *)&addr, sizeof(addr)));
}

static void reply(const struct sockaddr_un * peer, socklen_t size, const char * message)
{
    ssize_t n = sendto(server, message, strlen(message), 0, (const struct sockaddr *)peer, size);
    assert(n == (ssize_t)strlen(message) || (n < 0 && errno == ECONNREFUSED));
}

static bool managing, configured, associated, bad_password, pending_auth, protected_network;
static int saves, attempts;
static bool slow_select;
static char saved_tag[160];

#define PARAM_DIR "proc/net/rtl8723du/test7"
#define RATE_PATH PARAM_DIR "/rate_ctl"
#define LPS_PATH PARAM_DIR "/ps_info"
#define TX_INFO PARAM_DIR "/tx_info_msg"
#define TARGETS PARAM_DIR "/txpwr_total_dbm"
#define TX_HEADER                                                                                                      \
    "antenna_gain: 0\n20MHz, cch20:1\nrate         target = min((byr + btc + extra), rlmt, lmt, ulmt) + tpc\n"
#define TX_SAMPLE "status=station mode\nTx_Data_Rate=MCS7\nBW=20M,sgi=0\n"
#define TX_ROWS " OFDM_36M 1T   15 = ((17 0 -2), NA, NA, NA)  0\n MCS7 1T  13.50 = ((15 0 0), 13.50, NA, NA)  0\n"
#define HIGH_LPS "*IPS:\n IPS mode: Card Disable\n*LPS:\n LPS mode: MAX\n"

/* Emulate proc reports on the STATUS round trip following a write. A
 * regular file by itself would just echo commands, which must not pass. */
static bool emulate_driver;
static void driver_report(const char * path, const char * command, const char * report)
{
    g_autofree char * contents = NULL;
    assert(g_file_get_contents(path, &contents, NULL, NULL));
    if(g_str_has_prefix(contents, command)) write_value(path, report);
}

/* Only test-owned datagrams and a synthetic hotspot; never read a key back. */
static bool management_reply(const char * cmd, char * buf, size_t size)
{
    strcpy(buf, "OK\n");
    if(!strcmp(cmd, "STATUS")) {
        if(emulate_driver) {
            driver_report(RATE_PATH, "09 0\n", "FIXED OFDM_36M\n0x09 0\n");
            driver_report(RATE_PATH, "ff 0\n", "RA\n");
            driver_report(LPS_PATH, "1 0\n", "*LPS:\n LPS mode: NO LPS\n");
            driver_report(LPS_PATH, "1 2\n", HIGH_LPS);
        }
        if(associated)
            strcpy(buf,
                   protected_network
                       ? "wpa_state=COMPLETED\nid=7\nssid=Cafe\nkey_mgmt=WPA2-PSK\nfreq=2412\n"
                       : "wpa_state=COMPLETED\nid=7\nssid=Cafe\nkey_mgmt=NONE\nfreq=2412\nbssid=00:11:22:33:44:55\n");
        else
            strcpy(buf, "wpa_state=DISCONNECTED\n");
    } else if(!strcmp(cmd, "BSS CURRENT MASK=1887")) {
        strcpy(buf, "id=7\nbssid=00:11:22:33:44:55\nssid=Cafe\nfreq=2412\nlevel=-51\nflags=[ESS]\n");
    } else if(!strcmp(cmd, "LIST_NETWORKS")) {
        snprintf(buf, size, "network id / ssid / bssid / flags\n%s",
                 !configured    ? ""
                 : associated   ? "7\tCafe\tany\t[CURRENT]\n"
                 : bad_password ? "7\tCafe\tany\t[TEMP-DISABLED]\n"
                                : "7\tCafe\tany\t\n");
    } else if(!strcmp(cmd, "GET_NETWORK 7 id_str"))
        strcpy(buf, saved_tag);
    else if(!strcmp(cmd, "GET_NETWORK 7 key_mgmt"))
        strcpy(buf, protected_network ? "WPA-PSK" : "NONE");
    else if(!strcmp(cmd, "ADD_NETWORK")) {
        assert(!configured);
        configured = true;
        strcpy(buf, "7\n");
    } else if(!strcmp(cmd, "SET_NETWORK 7 ssid 43616665")) {
    } else if(!strcmp(cmd, "SET_NETWORK 7 key_mgmt WPA-PSK"))
        protected_network = true;
    else if(!strcmp(cmd, "SET_NETWORK 7 key_mgmt NONE"))
        protected_network = false;
    else if(!strcmp(cmd, "SET_NETWORK 7 proto RSN")) {
    } else if(g_str_has_prefix(cmd, "SET_NETWORK 7 psk ")) {
        const char * hex = cmd + strlen("SET_NETWORK 7 psk ");
        assert(strlen(hex) == 64 && strspn(hex, "0123456789abcdef") == 64);
    } else if(g_str_has_prefix(cmd, "SET_NETWORK 7 id_str ")) {
        g_strlcpy(saved_tag, cmd + strlen("SET_NETWORK 7 id_str "), sizeof(saved_tag));
    } else if(!strcmp(cmd, "SET_NETWORK 7 disabled 0") || !strcmp(cmd, "SET_NETWORK 7 disabled 1")) {
    } else if(!strcmp(cmd, "SELECT_NETWORK 7")) {
        attempts++;
        if(slow_select) g_usleep(650000);
        associated = !bad_password && !pending_auth;
    } else if(!strcmp(cmd, "RECONNECT"))
        associated = configured;
    else if(!strcmp(cmd, "SIGNAL_POLL"))
        strcpy(buf, "RSSI=-61\nLINKSPEED=72\n");
    else if(!strcmp(cmd, "DISCONNECT"))
        associated = false;
    else if(!strcmp(cmd, "REMOVE_NETWORK 7"))
        configured = associated = false;
    else if(!strcmp(cmd, "SAVE_CONFIG"))
        saves++;
    else
        return false;
    return true;
}

/* The observer fixture rejects every write; the management fixture accepts
 * only the narrowly enumerated commands above. */
static void serve(void)
{
    if(server < 0) return;
    struct sockaddr_un peer;
    socklen_t size = sizeof(peer);
    char cmd[256], buf[512];
    ssize_t n = recvfrom(server, cmd, sizeof(cmd) - 1, 0, (struct sockaddr *)&peer, &size);
    if(n < 0) {
        assert(errno == EAGAIN);
        return;
    }
    assert(size > offsetof(struct sockaddr_un, sun_path) + 1);
    assert(peer.sun_family == AF_UNIX && peer.sun_path[0] == '\0');
    cmd[n]                = 0;
    const char * response = "OK\n";
    if(managing && management_reply(cmd, buf, sizeof(buf)))
        response = buf;
    else if(!strcmp(cmd, "STATUS")) {
        response = mode == DISCONNECTED
                       ? "wpa_state=DISCONNECTED\n"
                       : "wpa_state=COMPLETED\nssid=Now\nbssid=00:11:22:33:44:55\nkey_mgmt=WPA2-PSK\nfreq=2412\n";
    } else if(!strcmp(cmd, "BSS CURRENT MASK=1887")) {
        response = "id=9\nbssid=00:11:22:33:44:55\nssid=Now\nfreq=2412\nlevel=-71\nflags=[WPA2-PSK-CCMP][ESS]\n";
    } else if(!strcmp(cmd, "ATTACH")) {
        monitor      = peer;
        monitor_size = size;
    } else if(!strcmp(cmd, "DETACH")) {
        return;
    } else if(!strcmp(cmd, "SCAN TYPE=ONLY use_id=1")) {
        scans++;
        assert(monitor_size);
        if(mode == REFUSE)
            response = "FAIL-BUSY\n";
        else {
            reply(&peer, size, "73\n");
            reply(&monitor, monitor_size, "<3>CTRL-EVENT-SCAN-RESULTS id=7");
            if(mode != TIMEOUT) reply(&monitor, monitor_size, "<3>CTRL-EVENT-SCAN-RESULTS id=73");
            return;
        }
    } else {
        int id = 0;
        if(strcmp(cmd, "BSS FIRST MASK=401a87")) {
            assert(sscanf(cmd, "BSS NEXT-%d MASK=401a87", &id) == 1);
            id++;
        }
        reads++;
        response = "";
        if(mode == MALFORMED)
            response = "FAIL\n";
        else if((mode == MANY || mode == CROWDED) && id < 40) {
            snprintf(buf, sizeof(buf), "id=%d\nage=0\nupdate_idx=3\nssid=Lab%02d\nflags=[ESS]\nfreq=2412\nlevel=-%d\n",
                     id, id, mode == CROWDED && id == 39 ? 98 : 90 - id);
            response = buf;
        } else if(mode != EMPTY && mode != DISCONNECTED && mode != MANY && mode != CROWDED && id < 4) {
            const char * name  = id == 0 ? "Now" : id == 2 && mode == REPLACE ? "Other" : "Cafe";
            const char * flags = id == 2 ? "[ESS]" : "[WPA2-PSK-CCMP][ESS]";
            int dbm            = id == 2 ? (mode == NORMAL ? -33 : -80) : id == 1 ? -78 : -50;
            snprintf(buf, sizeof(buf), "id=%d\nage=0\nupdate_idx=7\nssid=%s\nflags=%s\nfreq=5180\nlevel=%d\n", id, name,
                     flags, dbm);
            response = buf;
        } else if(id == 4 && mode == NORMAL)
            response = "id=4\nage=1\nupdate_idx=6\nssid=Old\nflags=[ESS]\nlevel=-39\n";
    }
    reply(&peer, size, response);
}

static void drain(void)
{
    gint64 deadline = g_get_monotonic_time() + 3 * G_USEC_PER_SEC;
    do {
        assert(g_get_monotonic_time() < deadline);
        serve();
        settings_tick(&m, 1);
        g_usleep(1000);
    } while(state->poll_pending || state->flow.op != WIFI_IDLE);
}

static void key(settings_key_t k)
{
    assert(settings_input(&m, k));
}

static void refresh(void)
{
    key(NAV_SCAN);
    key(NAV_SCAN);
    drain();
}

static void check_control(void)
{
    refresh();
    assert(state->observation.status == WLAN_READY && !scans && state->connected == 0 && wifi->count == 1);
    assert(!strcmp(state->networks[0].ip, "192.0.2.10") && state->networks[0].dbm == -71);
    refresh();
    assert(scans == 1 && state->scan_generation == 1 && wifi->count == 3);
    assert(!state->networks[1].secure && state->networks[2].secure && state->networks[2].dbm == -50);
    assert(settings_select(&m, 2));
    key(NAV_ENTER);
    assert(wifi->details && settings_select(&m, WIFI_CONNECT));
    key(NAV_ENTER);
    assert(wifi->details && !wifi->password && state->failure);
    key(NAV_BACK);
    mode = REORDER;
    refresh();
    assert(wifi->cursor == 3 && !state->networks[2].secure);
    mode = REPLACE;
    refresh();
    assert(!wifi->cursor && !wifi->details);
    key(NAV_ENTER);
    assert(!wifi->details && state->failure);
    mode = EMPTY;
    refresh();
    assert(state->observation.scan == SCAN_COMPLETE && wifi->count == 1);
    write_value("address", "");
    refresh();
    assert(state->connected == 0 && !*state->observation.address && strstr(wifi_status_text(state), "暂无 IPv4"));
    mode = DISCONNECTED;
    refresh();
    assert(state->observation.status == WLAN_READY && state->connected < 0 && !wifi->count);
    key(NAV_DOWN);
    key(NAV_ENTER);
    assert(state->flow.op == WIFI_SCANNING && !wifi->details);
    key(NAV_BACK);
    drain();
    mode = REFUSE;
    refresh();
    assert(state->observation.scan == SCAN_REFUSED);
    mode = MALFORMED;
    refresh();
    assert(state->observation.scan == SCAN_FAILED);
    mode       = TIMEOUT;
    int before = reads;
    refresh();
    assert(state->observation.scan == SCAN_TIMEOUT && reads == before);
    mode = MANY;
    refresh();
    assert(state->observation.truncated && wifi->count == 32 && !strcmp(state->networks[1].ssid, "Lab39"));
    assert(!strcmp(state->networks[31].ssid, "Lab09"));
    assert(settings_select(&m, 2));
    mode = CROWDED;
    refresh();
    assert(wifi->cursor == 32 && !strcmp(state->networks[31].ssid, "Lab39"));
    mode   = TIMEOUT;
    before = scans;
    key(NAV_SCAN);
    gint64 deadline = g_get_monotonic_time() + G_USEC_PER_SEC;
    while(scans == before) {
        assert(g_get_monotonic_time() < deadline);
        settings_tick(&m, 1);
        serve();
        g_usleep(1000);
    }
    key(NAV_BACK);
    key(NAV_BACK);
    drain();
    assert(m.page == PAGE_HOME && wifi->count == 32);
    key(NAV_ENTER);
    key(NAV_ENTER);
    assert(wifi->details);
    uint64_t token = state->observation.token[0];
    write_value("sys/class/net/test7/ifindex", "9");
    g_usleep(3100000);
    drain();
    assert(!wifi->details && !wifi->cursor && wifi->count == 1 && state->observation.token[0] != token);
}

static void check_tx_power(void)
{
    wlan_link_t link = {.name = "test7", .index = 10};
    assert(!g_mkdir_with_parents(PARAM_DIR, 0700));
    assert(!wlan_tx_power_read(&link, 1, WIFI_RATE_AUTO).valid);
    write_value(TX_INFO, TX_SAMPLE);
    write_value(TARGETS, TX_HEADER TX_ROWS);
    wifi_tx_power_t tx = wlan_tx_power_read(&link, 1, WIFI_RATE_AUTO);
    assert(tx.valid && tx.mbm == 1350);
    assert(!wlan_tx_power_read(&link, 2, WIFI_RATE_AUTO).valid);
    assert(!wlan_tx_power_read(&link, 1, WIFI_RATE_36).valid);
    write_value(TX_INFO, "status=station mode\nTx_Data_Rate=OFDM_36M\n");
    tx = wlan_tx_power_read(&link, 1, WIFI_RATE_36);
    assert(tx.valid && tx.mbm == 1500);
    write_value(TX_INFO, TX_SAMPLE "Tx_Data_Rate=MCS0\n");
    assert(!wlan_tx_power_read(&link, 1, WIFI_RATE_AUTO).valid);
    write_value(TX_INFO, TX_SAMPLE);
    write_value(TARGETS, TX_HEADER TX_ROWS TX_ROWS);
    assert(!wlan_tx_power_read(&link, 1, WIFI_RATE_AUTO).valid);
    write_value(TARGETS, TX_HEADER "MCS7 1T NA = (13)\n");
    assert(!wlan_tx_power_read(&link, 1, WIFI_RATE_AUTO).valid);
    write_value(TARGETS, TX_HEADER "MCS7 1T 13 = (13)");
    assert(!wlan_tx_power_read(&link, 1, WIFI_RATE_AUTO).valid);
    write_value(TARGETS, TX_HEADER "MCS7 1T -0.50 = (0)\n");
    tx = wlan_tx_power_read(&link, 1, WIFI_RATE_AUTO);
    assert(tx.valid && tx.mbm == -50);
    write_value(TARGETS, TX_HEADER "MCS7 1T 0 = (0)\n");
    tx = wlan_tx_power_read(&link, 1, WIFI_RATE_AUTO);
    assert(tx.valid && !tx.mbm);
    write_value(TARGETS, TX_HEADER TX_ROWS);
    write_value(RATE_PATH, "RA\n");
    refresh();
    assert(state->observation.tx_power.valid && state->observation.tx_power.mbm == 1350);
    assert(!unlink(TARGETS));
    refresh();
    assert(!state->observation.tx_power.valid && state->observation.param[WIFI_TX_RATE] == WIFI_RATE_AUTO);
    write_value(TARGETS, TX_HEADER TX_ROWS);
    refresh();
    assert(state->observation.tx_power.valid);
}

static void check_params(void)
{
    assert(!g_mkdir_with_parents(PARAM_DIR, 0700));
    write_value(RATE_PATH, "RA\n");
    write_value(LPS_PATH, HIGH_LPS);
    emulate_driver = true;
    refresh();
    assert(state->observation.param[WIFI_TX_RATE] == WIFI_RATE_AUTO);
    assert(state->observation.param[WIFI_LPS] == WIFI_LPS_MAX);
    assert(settings_select(&m, 2));
    key(NAV_LEFT);
    key(NAV_DOWN);
    assert(wifi->cursor == WIFI_SETTINGS);
    key(NAV_SCAN);
    key(NAV_ENTER);
    assert(wifi->local.open && state->flow.op == WIFI_IDLE);
    key(NAV_ENTER);
    assert(wifi->local.picking && !wifi->local.choice && !settings_select(&m, 4));
    key(NAV_DOWN);
    key(NAV_BACK);
    assert(!wifi->local.picking && !state->flow.count && state->observation.param[WIFI_TX_RATE] == WIFI_RATE_AUTO);
    key(NAV_ENTER);
    key(NAV_DOWN);
    key(NAV_DOWN);
    key(NAV_ENTER);
    assert(state->flow.op == WIFI_SET_PARAM && !settings_select(&m, 1));
    drain();
    assert(!state->failure && state->observation.param[WIFI_TX_RATE] == WIFI_RATE_36);
    assert(wifi->local.open && wifi->cursor == WIFI_SETTINGS);
    assert(settings_select(&m, WIFI_LPS));
    key(NAV_ENTER);
    assert(wifi->local.choice == 2 && settings_select(&m, 0));
    key(NAV_ENTER);
    drain();
    assert(!state->failure && state->observation.param[WIFI_LPS] == WIFI_LPS_OFF);
    assert(state->observation.param[WIFI_TX_RATE] == WIFI_RATE_36 && !configured && !saves);

    /* Stale draft: do not overwrite an external change between polls. */
    key(NAV_ENTER);
    key(NAV_DOWN);
    write_value(LPS_PATH, HIGH_LPS);
    key(NAV_ENTER);
    drain();
    assert(state->failure && state->observation.param[WIFI_LPS] == WIFI_LPS_MAX);
    key(NAV_UP);
    key(NAV_ENTER);
    assert(settings_select(&m, 0));
    key(NAV_ENTER);
    drain();
    assert(!state->failure && state->observation.param[WIFI_TX_RATE] == WIFI_RATE_AUTO);

    /* Exercise write denial where the runner enforces owner permissions
     * (a privileged CI process may still be able to write). */
    assert(!chmod(RATE_PATH, 0400));
    if(access(RATE_PATH, W_OK) != 0) {
        key(NAV_ENTER);
        key(NAV_DOWN);
        key(NAV_ENTER);
        drain();
        assert(state->failure && state->observation.param[WIFI_TX_RATE] == WIFI_RATE_AUTO);
        assert(state->observation.param[WIFI_LPS] == WIFI_LPS_MAX && wifi->local.open);
    }
    assert(!chmod(RATE_PATH, 0600));

    /* An unrecognized response is not a successful write. */
    emulate_driver = false;
    key(NAV_ENTER);
    key(NAV_DOWN);
    key(NAV_ENTER);
    drain();
    assert(state->failure && !state->observation.param[WIFI_TX_RATE]);
    assert(state->observation.param[WIFI_LPS] == WIFI_LPS_MAX);
    key(NAV_ENTER);
    assert(state->failure && !wifi->local.picking);
    key(NAV_BACK);
    assert(wifi->cursor == WIFI_SETTINGS);
    key(NAV_RIGHT);
    assert(wifi->cursor == 2);

    write_value(RATE_PATH, "FIXED OFDM_54M\n0x0b 0\n");
    write_value(LPS_PATH, "*LPS:\n LPS mode: MIN\n");
    refresh();
    assert(state->observation.param[WIFI_TX_RATE] == WIFI_RATE_54 &&
           state->observation.param[WIFI_LPS] == WIFI_LPS_MIN);
    assert(settings_select(&m, WIFI_SETTINGS));
    key(NAV_ENTER);
    key(NAV_ENTER);
    assert(wifi->local.picking);
    write_value("sys/class/net/test7/ifindex", "10");
    wifi->backend->scan(state); /* force background publication with an identical value but new binding */
    drain();
    assert(!wifi->local.picking && state->failure && wifi->local.open);
    key(NAV_BACK);
    assert(!unlink(RATE_PATH) && !unlink(LPS_PATH));
    assert(!rmdir(PARAM_DIR) && !rmdir("proc/net/rtl8723du") && !rmdir("proc/net") && !rmdir("proc"));
    refresh();
    assert(!state->observation.param[WIFI_TX_RATE] && !state->observation.param[WIFI_LPS]);
}

static void check_managed(void)
{
    managing = true;
    write_value("manage", "1");
    mode = NORMAL;
    refresh();
    assert(state->observation.managed && state->connected < 0 && wifi->count == 3);
    check_params();
    assert(settings_select(&m, 2));
    key(NAV_ENTER);
    key(NAV_ENTER);
    assert(wifi->password);
    bad_password = true;
    assert(settings_wifi_submit_password(wifi, "fixture-only"));
    drain();
    assert(!configured && !saves && state->failure && !state->flow.count && wifi->details);
    key(NAV_ENTER);
    assert(wifi->password);
    bad_password = false;
    pending_auth = true;
    assert(settings_wifi_submit_password(wifi, "fixture-only"));
    gint64 until = g_get_monotonic_time() + G_USEC_PER_SEC;
    while(attempts < 2) {
        assert(g_get_monotonic_time() < until);
        serve();
        settings_tick(&m, 1);
        g_usleep(1000);
    }
    key(NAV_BACK);
    drain();
    assert(!configured && !saves && state->failure);
    pending_auth = false;
    key(NAV_ENTER);
    assert(wifi->password && settings_wifi_submit_password(wifi, "fixture-only"));
    drain();
    assert(!state->failure && configured && associated && saves == 1 && state->connected == 0);
    assert(state->saved[0] && state->auto_join[0] && state->ping.state == NET_PING_NO_REPLY);
    assert(state->networks[0].mbps == 72 && !strcmp(state->networks[0].ip, "192.0.2.10"));
    check_tx_power();
    assert(settings_select(&m, 1));
    key(NAV_ENTER);
    assert(settings_select(&m, WIFI_AUTO));
    key(NAV_ENTER);
    drain();
    assert(wifi->details && !state->auto_join[0] && state->connected == 0 && saves == 2);
    assert(settings_select(&m, WIFI_IP));
    key(NAV_ENTER);
    key(NAV_RIGHT);
    strcpy(wifi->editor.draft.value[IP_ADDRESS], "192.0.2.12");
    assert(settings_select(&m, IP_SAVE));
    write_value("reject-address", "1");
    key(NAV_ENTER);
    drain();
    assert(state->failure && wifi->editor.open && wifi_ip_dirty(wifi) && saves == 2);
    assert(!unlink("reject-address"));
    key(NAV_ENTER);
    drain();
    assert(!state->failure && !wifi->editor.open && state->ip[0].manual && saves == 3);
    assert(!strcmp(state->networks[0].ip, "192.0.2.12"));
    key(NAV_SCAN);
    drain();
    assert(wifi->details && saves == 3);
    assert(settings_select(&m, WIFI_CONNECT));
    key(NAV_ENTER);
    drain();
    assert(!associated && configured && state->connected < 0 && wifi->group_size[WIFI_SAVED] == 1);
    assert(!state->observation.tx_power.valid);
    assert(!unlink(TX_INFO) && !unlink(TARGETS) && !unlink(RATE_PATH));
    assert(!rmdir(PARAM_DIR) && !rmdir("proc/net/rtl8723du") && !rmdir("proc/net") && !rmdir("proc"));
    assert(settings_select(&m, 1));
    key(NAV_ENTER);
    /* A slow radio may take more than half a second to start the scan
     * after re-enabling a disabled, saved profile. No new password or save. */
    int before  = attempts;
    slow_select = true;
    key(NAV_ENTER);
    drain();
    slow_select = false;
    assert(attempts == before + 1 && !state->failure && associated && state->connected == 0);
    assert(saves == 3 && !state->auto_join[0] && state->ip[0].manual && !wifi->password);
    key(NAV_ENTER);
    key(NAV_ENTER);
    drain();
    assert(!associated && state->connected < 0 && wifi->group_size[WIFI_SAVED] == 1);
    assert(settings_select(&m, 1));
    key(NAV_ENTER);
    assert(settings_select(&m, WIFI_FORGET));
    key(NAV_ENTER);
    assert(wifi->confirm && configured);
    key(NAV_ENTER);
    drain();
    assert(!configured && !wifi->details && saves == 4);
    key(NAV_LEFT);
    key(NAV_ENTER);
    drain();
    assert(!state->enabled && !wifi->count && state->observation.managed);
    key(NAV_ENTER);
    drain();
    assert(state->enabled && !state->failure && wifi->count == 3);
    assert(settings_select(&m, 1));
    key(NAV_ENTER);
    key(NAV_ENTER);
    assert(!wifi->password && state->flow.op == WIFI_JOINING);
    drain();
    assert(associated && !protected_network && state->connected == 0 && !state->networks[0].secure);
    assert(!state->saved[1] && state->networks[1].secure);
    key(NAV_LEFT);
    key(NAV_ENTER);
    drain();
    assert(configured && !associated && !state->enabled);
    key(NAV_RIGHT);
    key(NAV_ENTER);
    key(NAV_ENTER);
    assert(wifi->local.open && !wifi->local.picking && state->failure && state->flow.op == WIFI_IDLE);
    key(NAV_BACK);
    key(NAV_LEFT);
    key(NAV_ENTER);
    drain();
    assert(configured && associated && state->enabled && state->connected == 0 && state->auto_join[0]);
    assert(!unlink("manage"));
    managing = false;
}

int main(void)
{
    check_parser();
    check_invisible_slot();
    g_autofree char * root = g_dir_make_tmp("setting-wlan-XXXXXX", NULL);
    assert(root && !chdir(root) && g_setenv("PGS_WLAN_FIXTURE", root, true));
    assert(!g_mkdir_with_parents("sys/class/net", 0700));
    settings_init(&m);
    drain();
    assert(state->observation.status == WLAN_ABSENT);
    key(NAV_ENTER);
    assert(m.page == PAGE_WLAN);
    assert(!g_mkdir_with_parents("sys/class/net/test7/phy80211", 0700));
    assert(!g_mkdir_with_parents("sys/class/net/test8/wireless", 0700));
    refresh();
    assert(state->observation.status == WLAN_MULTIPLE);
    assert(!rmdir("sys/class/net/test8/wireless"));
    write_value("sys/class/net/test7/ifindex", "8");
    write_value("sys/class/net/test7/flags", "0x1002");
    assert(!g_mkdir_with_parents("sys/class/rfkill/rfkill5", 0700));
    assert(!symlink("../../net/test7/phy80211", "sys/class/rfkill/rfkill5/device"));
    write_value("sys/class/rfkill/rfkill5/type", "wlan\n");
    write_value("sys/class/rfkill/rfkill5/hard", "1");
    write_value("sys/class/rfkill/rfkill5/soft", "0");
    refresh();
    assert(state->observation.status == WLAN_BLOCKED && state->observation.radio == RADIO_HARD_BLOCK);
    write_value("sys/class/rfkill/rfkill5/hard", "0");
    write_value("sys/class/rfkill/rfkill5/soft", "1");
    refresh();
    assert(state->observation.status == WLAN_BLOCKED && state->observation.radio == RADIO_SOFT_BLOCK);
    write_value("sys/class/rfkill/rfkill5/soft", "0");
    refresh();
    assert(state->observation.status == WLAN_NO_CONTROL && !state->observation.up);
    assert(!g_mkdir_with_parents("var/run/wpa_supplicant", 0700));
    const char * path = "var/run/wpa_supplicant/test7";
    start_server(path);
    refresh();
    assert(state->observation.status == WLAN_DISABLED);
    write_value("sys/class/net/test7/flags", "0x1003");
    write_value("address", "192.0.2.10");
    check_control();
    close(server);
    server = -1;
    assert(!unlink(path));
    refresh();
    assert(state->observation.status == WLAN_NO_CONTROL && state->connected < 0 && !wifi->count);
    start_server(path);
    refresh();
    assert(state->observation.status == WLAN_READY && wifi->count == 1);
    check_managed();
    key(NAV_SCAN);
    settings_tick(&m, 1);
    wifi->backend->close(state);
    close(server);
    assert(!unlink(path));
    const char * files[] = {"address",
                            "sys/class/net/test7/ifindex",
                            "sys/class/net/test7/flags",
                            "sys/class/rfkill/rfkill5/type",
                            "sys/class/rfkill/rfkill5/hard",
                            "sys/class/rfkill/rfkill5/soft",
                            "sys/class/rfkill/rfkill5/device"};
    for(size_t i = 0; i < G_N_ELEMENTS(files); i++) assert(!unlink(files[i]));
    const char * dirs[] = {"sys/class/net/test7/phy80211",
                           "sys/class/net/test7",
                           "sys/class/net/test8",
                           "sys/class/net",
                           "sys/class/rfkill/rfkill5",
                           "sys/class/rfkill",
                           "sys/class",
                           "sys",
                           "var/run/wpa_supplicant",
                           "var/run",
                           "var"};
    for(size_t i = 0; i < G_N_ELEMENTS(dirs); i++) assert(!rmdir(dirs[i]));
    assert(!chdir("/") && !rmdir(root));
    return 0;
}
