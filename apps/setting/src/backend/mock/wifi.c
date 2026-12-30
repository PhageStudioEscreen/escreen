#include "backend/wifi_backend.h"
#include "backend/mock/network_ping.h"

#include <string.h>
#include <stdlib.h>

static const settings_network_t networks[] = {
    /* SSID, RSSI, channel, secured, DHCP address, router, link Mbps, standard */
    {"Studio", -42, 36, true, "192.168.2.36", "192.168.2.1", 1201, "Wi-Fi 6", "5 GHz", "WPA2 个人级", "255.255.255.0",
     "192.168.2.1"},
    {"Home", -57, 11, true, "192.168.1.18", "192.168.1.1", 144, "Wi-Fi 4", "2.4 GHz", "WPA2 个人级", "255.255.255.0",
     "192.168.1.1"},
    {"Workshop", -65, 149, true, "192.168.0.34", "192.168.0.1", 433, "Wi-Fi 5", "5 GHz", "WPA2 个人级", "255.255.255.0",
     "192.168.0.1"},
    {"访客网络", -48, 1, false, "192.168.3.66", "192.168.3.1", 72, "Wi-Fi 4", "2.4 GHz", "开放网络", "255.255.255.0",
     "192.168.3.1"},
    {"Pixel Hotspot", -63, 44, true, "192.168.4.55", "192.168.4.1", 600, "Wi-Fi 6", "5 GHz", "WPA2 个人级",
     "255.255.255.0", "192.168.4.1"},
    {"Coffee House", -76, 11, false, "192.168.5.37", "192.168.5.1", 52, "Wi-Fi 4", "2.4 GHz", "开放网络",
     "255.255.255.0", "192.168.5.1"},
    {"Living Room", -64, 6, true, "192.168.6.28", "192.168.6.1", 144, "Wi-Fi 4", "2.4 GHz", "WPA2 个人级",
     "255.255.255.0", "192.168.6.1"},
    {"会议室 A", -67, 153, true, "192.168.7.19", "192.168.7.1", 390, "Wi-Fi 5", "5 GHz", "WPA2 个人级", "255.255.255.0",
     "192.168.7.1"},
    {"Mi Router AX3000", -69, 48, true, "192.168.8.72", "192.168.8.1", 360, "Wi-Fi 6", "5 GHz", "WPA2 个人级",
     "255.255.255.0", "192.168.8.1"},
    {"楼下书店", -73, 1, false, "192.168.9.21", "192.168.9.1", 65, "Wi-Fi 4", "2.4 GHz", "开放网络", "255.255.255.0",
     "192.168.9.1"},
    {"Garden", -80, 6, true, "10.0.0.112", "10.0.0.1", 26, "Wi-Fi 4", "2.4 GHz", "WPA2 个人级", "255.255.255.0",
     "10.0.0.1"}};

/* Two snapshots ordered by signal strength. Home is saved but out of range
 * in the second snapshot. A connected network appears only once. */
static const int scans[][10] = {{0, 3, 1, 4, 6, 2, 7, 8, 9, 10}, {0, 3, 4, 6, 2, 7, 8, 9, 5, 10}};
#define SCAN_SIZE (sizeof(scans[0]) / sizeof(scans[0][0]))

static void publish_scan(wifi_snapshot_t * w)
{
    unsigned index = w->scan_generation % (sizeof(scans) / sizeof(scans[0]));
    memcpy(w->visible, scans[index], sizeof(scans[0]));
    w->visible_count = SCAN_SIZE;
}

/* Simulated RF targets depend on the rate, not the sleep policy. */
static void update_tx_power(wifi_snapshot_t * w)
{
    static const int mbm[] = {
        [WIFI_RATE_AUTO] = 1300, [WIFI_RATE_24] = 1600, [WIFI_RATE_36] = 1500, [WIFI_RATE_54] = 1400};
    int mode                = w->observation.param[WIFI_TX_RATE];
    w->observation.tx_power = (wifi_tx_power_t){0};
    if(w->connected >= 0 && mode >= WIFI_RATE_AUTO && mode <= WIFI_RATE_54)
        w->observation.tx_power = (wifi_tx_power_t){.valid = true, .mbm = mbm[mode]};
}

static void init(wifi_snapshot_t * w)
{
    *w = (wifi_snapshot_t){.observation.param = {[WIFI_TX_RATE] = WIFI_RATE_AUTO, [WIFI_LPS] = WIFI_LPS_MAX},
                           .networks          = networks,
                           .network_count     = sizeof(networks) / sizeof(networks[0]),
                           .enabled           = true,
                           .simulated         = true,
                           .connected         = 0,
                           .last              = 0,
                           .saved             = {true, true, true},
                           .auto_join         = {true, true}};
    publish_scan(w);
    update_tx_power(w);
#ifndef PGS_SETTING_TESTS_ONLY
    /* Exercise the device UI without ever probing the host network. */
    const char * mode = getenv("PGS_SIM_WLAN");
    if(mode && (!strcmp(mode, "ready") || !strcmp(mode, "waiting"))) {
        bool ready     = !strcmp(mode, "ready");
        w->observation = (wlan_observation_t){.status    = ready ? WLAN_READY : WLAN_NO_CONTROL,
                                              .interface = "wlan0",
                                              .up        = ready,
                                              .radio     = RADIO_CLEAR,
                                              .scan      = ready ? SCAN_COMPLETE : SCAN_NONE};
        if(ready)
            strcpy(w->observation.address, networks[0].ip);
        else {
            w->enabled       = false;
            w->connected     = -1;
            w->visible_count = 0;
        }
        memset(w->saved, 0, sizeof(w->saved));
        for(int i = 0; i < w->network_count; i++) w->observation.token[i] = i + 1;
    }
#endif
}

static uint32_t duration_ms(const wifi_flow_t * f)
{
    static const uint32_t duration[] = {[STEP_DISCONNECT] = 1000,
                                        [STEP_ASSOCIATE]  = 850,
                                        [STEP_AUTH]       = 950,
                                        [STEP_IP]         = 1050,
                                        [STEP_CHECK]      = NETWORK_CHECK_TIMEOUT_MS};
    if(f->op == WIFI_SCANNING) return 1800;
    if(!f->count) return 0;
    if(f->step == f->count) return f->op == WIFI_JOINING ? NETWORK_RESULT_MS : 950;
    return duration[f->steps[f->step]];
}

/* Until the new IP is ready, cancellation preserves the old association
 * and its reachability result. Testing the internet is not part of joining. */
static void wifi_start(wifi_snapshot_t * w, wifi_operation_t op, int id)
{
    wifi_flow_t * f = &w->flow;
    *f              = (wifi_flow_t){.op = op, .id = id};
    if(w->connected >= 0) f->steps[f->count++] = STEP_DISCONNECT;
    if(op == WIFI_JOINING) {
        f->steps[f->count++] = STEP_ASSOCIATE;
        if(w->networks[id].secure) f->steps[f->count++] = STEP_AUTH;
        f->steps[f->count++] = STEP_IP;
        f->steps[f->count++] = STEP_CHECK;
    }
    f->duration_ms = duration_ms(f);
}

static void wifi_forget(wifi_snapshot_t * w, int id)
{
    w->saved[id] = w->auto_join[id] = false;
    if(w->last == id) w->last = -1;
    w->ip[id] = (wifi_ip_config_t){0};
}

static void publish_connection(wifi_snapshot_t * w)
{
    int id = w->flow.id;
    if(w->flow.op == WIFI_JOINING) {
        if(!w->saved[id]) w->saved[id] = w->auto_join[id] = true;
        w->connected = w->last = id;
        mock_ping_wifi(&w->ping);
    } else {
        mock_ping_cancel(&w->ping);
        w->connected = -1;
        if(w->flow.op == WIFI_DISABLING) w->enabled = false;
        if(w->flow.op == WIFI_FORGETTING) wifi_forget(w, id);
    }
    if(!w->enabled) w->visible_count = 0;
    update_tx_power(w);
}

static void scan(wifi_snapshot_t * w)
{
    w->flow             = (wifi_flow_t){.op = WIFI_SCANNING};
    w->flow.duration_ms = duration_ms(&w->flow);
}

static void set_param(wifi_snapshot_t * w, wifi_param_t param, int value)
{
    if(w->enabled && !wifi_read_only(w) && w->flow.op == WIFI_IDLE && value > 0 && value <= wifi_param_count(param)) {
        w->observation.param[param] = value;
        if(param == WIFI_TX_RATE) update_tx_power(w);
    }
}

static void power(wifi_snapshot_t * w, bool enabled)
{
    if(!enabled && w->connected >= 0) {
        wifi_start(w, WIFI_DISABLING, w->connected);
        return;
    }
    w->enabled = enabled;
    if(!enabled) {
        w->visible_count = 0;
        return;
    }
    publish_scan(w);
    int join = -1;
    for(int j = 0; j < w->visible_count; j++) {
        int id = w->visible[j];
        if(w->auto_join[id] && (join < 0 || id == w->last)) join = id;
    }
    if(join >= 0) wifi_start(w, WIFI_JOINING, join);
}

static void join(wifi_snapshot_t * w, int id, const char * password)
{
    (void)password; /* No authentication or credential storage in the mock. */
    wifi_start(w, WIFI_JOINING, id);
}

static void leave(wifi_snapshot_t * w, int id)
{
    wifi_start(w, WIFI_LEAVING, id);
}

static void forget(wifi_snapshot_t * w, int id)
{
    if(id == w->connected)
        wifi_start(w, WIFI_FORGETTING, id);
    else
        wifi_forget(w, id);
}

static void set_auto_join(wifi_snapshot_t * w, int id, bool enabled)
{
    w->auto_join[id] = enabled;
}

static void save_ip(wifi_snapshot_t * w, int id, const wifi_ip_config_t * config)
{
    if(id == w->connected && !wifi_ip_equal(&w->ip[id], config)) mock_ping_cancel(&w->ping);
    if(config->manual)
        w->ip[id] = *config;
    else
        w->ip[id].manual = false; /* Preserve only previously committed static settings. */
}

static bool checking(const wifi_flow_t * f)
{
    return f->step < f->count && f->steps[f->step] == STEP_CHECK;
}

static void end_check(wifi_snapshot_t * w)
{
    wifi_flow_t * f = &w->flow;
    f->step         = f->count;
    f->elapsed_ms   = 0;
    f->duration_ms  = duration_ms(f);
    w->poll_pending = w->ping.job != NULL;
}

static void cancel(wifi_snapshot_t * w)
{
    if(checking(&w->flow)) {
        mock_ping_cancel(&w->ping);
        end_check(w);
        return;
    }
    w->flow = (wifi_flow_t){0};
}

static wifi_update_t poll(wifi_snapshot_t * w, uint32_t elapsed_ms)
{
    wifi_flow_t * f      = &w->flow;
    wifi_update_t result = WIFI_NO_CHANGE;
    mock_ping_poll(&w->ping);
    if(w->poll_pending && !w->ping.job) w->poll_pending = false;
    if(checking(f)) {
        uint32_t left = f->duration_ms - f->elapsed_ms;
        f->elapsed_ms += elapsed_ms < left ? elapsed_ms : left;
        if(f->elapsed_ms < NETWORK_CHECK_MIN_MS) return WIFI_NO_CHANGE;
        if(w->ping.state == NET_PING_RUNNING) {
            if(f->elapsed_ms < f->duration_ms) return WIFI_NO_CHANGE;
            mock_ping_cancel(&w->ping);
            w->ping.state = NET_PING_NO_REPLY;
        }
        end_check(w);
        return WIFI_PROGRESS;
    }
    while(f->duration_ms) {
        uint32_t left = f->duration_ms - f->elapsed_ms;
        if(elapsed_ms < left) {
            f->elapsed_ms += elapsed_ms;
            break;
        }
        elapsed_ms -= left;
        f->elapsed_ms = 0;
        if(result == WIFI_NO_CHANGE) result = WIFI_PROGRESS;
        if(f->op == WIFI_SCANNING) {
            w->scan_generation++;
            publish_scan(w);
            cancel(w);
            return WIFI_SNAPSHOT;
        }
        if(f->step == f->count) {
            cancel(w);
            break;
        }
        f->step++;
        f->duration_ms = duration_ms(f);
        if(checking(f) || f->step == f->count) {
            publish_connection(w);
            /* Time spent in earlier stages predates the asynchronous probe. */
            if(checking(f)) return WIFI_SNAPSHOT;
            result = WIFI_SNAPSHOT;
        }
    }
    return result;
}

const wifi_backend_t mock_wifi_backend = {.init          = init,
                                          .scan          = scan,
                                          .power         = power,
                                          .join          = join,
                                          .leave         = leave,
                                          .forget        = forget,
                                          .set_auto_join = set_auto_join,
                                          .save_ip       = save_ip,
                                          .set_param     = set_param,
                                          .cancel        = cancel,
                                          .poll          = poll};
