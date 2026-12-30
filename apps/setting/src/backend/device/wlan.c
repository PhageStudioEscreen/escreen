#include "backend/device/wlan.h"
#include "backend/device/wlan_station.h"
#include "backend/device/wlan_link.h"
#include "backend/device/wlan_background.h"
#include <fcntl.h>
#include <sys/file.h>
#include <openssl/crypto.h>

#include <arpa/inet.h>
#include <errno.h>
#include <glib.h>
#include <net/if.h>
#include <poll.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/un.h>
#include <unistd.h>

/* Only the fixture binary can redirect reads. A PC preview always uses mock. */
#ifdef PGS_WLAN_FIXTURE
#define ROOT g_getenv("PGS_WLAN_FIXTURE")
#define SCAN_MS 400
#else
#define ROOT "/"
#define SCAN_MS 10000
#endif

typedef struct
{
    unsigned index;
    ino_t socket;
    struct timespec created;
} binding_t;

typedef struct
{
    binding_t binding;
    wlan_observation_t info;
    wlan_ap_t current;
    wlan_results_t results;
    wlan_profiles_t profiles;
    ipv4_values_t values;
    unsigned rate;
} report_t;

typedef struct
{
    GThread * thread;
    gint ready, cancelled;
    gint64 next;
    bool requested, scanning;
    report_t pending, last;
    const wlan_ap_t *rows[WIFI_CAPACITY], *preferred;
    settings_network_t networks[WIFI_CAPACITY];
    uint64_t serial;
    wlan_command_t queued, running;
    gint stop_action, progress;
    const char * error;
    bool retry_password;
    wlan_ap_t retry_target;
    network_ping_state_t ping;
    wlan_link_t link;
} observer_t;

static bool attribute(const char * dir, const char * name, unsigned * value)
{
    g_autofree char * path = g_build_filename(dir, name, NULL);
    g_autofree char * text = NULL;
    if(!g_file_get_contents(path, &text, NULL, NULL)) return false;
    char * end;
    errno           = 0;
    unsigned long n = strtoul(text, &end, 0);
    if(errno || end == text || (*end && strcmp(end, "\n")) || n > G_MAXUINT) return false;
    *value = n;
    return true;
}

static wlan_radio_t radio_state(const char * net)
{
    g_autofree char * phy = g_build_filename(net, "phy80211", NULL);
    struct stat a, b;
    if(stat(phy, &a)) return RADIO_UNKNOWN;
    g_autofree char * root = g_build_filename(ROOT, "sys/class/rfkill", NULL);
    g_autoptr(GDir) dir    = g_dir_open(root, 0, NULL);
    if(!dir) return RADIO_UNKNOWN;
    const char * name;
    while((name = g_dir_read_name(dir))) {
        g_autofree char * path   = g_build_filename(root, name, NULL);
        g_autofree char * device = g_build_filename(path, "device", NULL);
        g_autofree char * type   = g_build_filename(path, "type", NULL);
        g_autofree char * text   = NULL;
        if(stat(device, &b) || a.st_dev != b.st_dev || a.st_ino != b.st_ino ||
           !g_file_get_contents(type, &text, NULL, NULL) || strcmp(g_strchomp(text), "wlan"))
            continue;
        unsigned hard, soft;
        if(attribute(path, "hard", &hard) && attribute(path, "soft", &soft))
            return hard ? RADIO_HARD_BLOCK : soft ? RADIO_SOFT_BLOCK : RADIO_CLEAR;
    }
    return RADIO_UNKNOWN;
}

static void read_address(wlan_observation_t * info)
{
#ifdef PGS_WLAN_FIXTURE
    g_autofree char * file = g_build_filename(ROOT, "address", NULL);
    g_autofree char * ip   = NULL;
    struct in_addr addr;
    if(g_file_get_contents(file, &ip, NULL, NULL) && inet_pton(AF_INET, g_strchomp(ip), &addr) == 1)
        inet_ntop(AF_INET, &addr, info->address, sizeof(info->address));
#else
    int fd = socket(AF_INET, SOCK_DGRAM | SOCK_CLOEXEC, 0);
    if(fd < 0) return;
    struct ifreq req = {0};
    g_strlcpy(req.ifr_name, info->interface, sizeof(req.ifr_name));
    if(!ioctl(fd, SIOCGIFADDR, &req)) {
        const struct sockaddr_in * addr = (const struct sockaddr_in *)&req.ifr_addr;
        inet_ntop(AF_INET, &addr->sin_addr, info->address, sizeof(info->address));
    }
    close(fd);
#endif
}

static bool binding(const char * net, const char * socket_path, binding_t * b)
{
    struct stat st;
    if(!attribute(net, "ifindex", &b->index) || !b->index) {
        errno = ENODEV;
        return false;
    }
    if(stat(socket_path, &st) || !S_ISSOCK(st.st_mode)) return false;
    b->socket  = st.st_ino;
    b->created = st.st_ctim;
    return true;
}

static bool same_binding(const binding_t * a, const binding_t * b)
{
    return a->index == b->index && a->socket == b->socket && a->created.tv_sec == b->created.tv_sec &&
           a->created.tv_nsec == b->created.tv_nsec;
}

static int control_socket(const char * path)
{
    struct sockaddr_un addr = {.sun_family = AF_UNIX};
    if(strlen(path) >= sizeof(addr.sun_path)) return -1;
    int fd = socket(AF_UNIX, SOCK_DGRAM | SOCK_CLOEXEC | SOCK_NONBLOCK, 0);
    if(fd < 0) return -1;
    strcpy(addr.sun_path, path);
    /* Linux autobinds an unbound AF_UNIX datagram socket on connect
     * with SO_PASSCRED. Keep the abstract reply address, not the ancillary data. */
    const int on = 1, off = 0;
    if(setsockopt(fd, SOL_SOCKET, SO_PASSCRED, &on, sizeof(on)) ||
       connect(fd, (struct sockaddr *)&addr, sizeof(addr)) ||
       setsockopt(fd, SOL_SOCKET, SO_PASSCRED, &off, sizeof(off))) {
        close(fd);
        return -1;
    }
    return fd;
}

/* Use separate command and event sockets. Deadlines cover all datagrams,
 * including unrelated events; cancellation never sends ABORT_SCAN. */
enum { RESPONSE = 4096 };
static int receive_data(observer_t * o, int fd, char * buf, gint64 deadline)
{
    while(!g_atomic_int_get(&o->cancelled)) {
        gint64 left = deadline - g_get_monotonic_time();
        if(left <= 0) return -1;
        struct pollfd p = {.fd = fd, .events = POLLIN};
        int ret         = poll(&p, 1, MIN(50, (left + 999) / 1000));
        if(!ret || (ret < 0 && errno == EINTR)) continue;
        if(ret < 0 || !(p.revents & POLLIN)) break;
        ssize_t size = recv(fd, buf, RESPONSE, MSG_TRUNC);
        if(size < 0 || size >= RESPONSE || memchr(buf, 0, size)) break;
        buf[size] = 0;
        return size;
    }
    return -1;
}

static int request(observer_t * o, int fd, const char * command, char * buf, gint64 deadline)
{
    size_t len = strlen(command);
    if(g_atomic_int_get(&o->cancelled) || g_get_monotonic_time() >= deadline ||
       send(fd, command, len, 0) != (ssize_t)len)
        return -1;
    /* Starting a saved network can stall the control loop during driver
     * scans. Keep idle probes short without aborting a valid association. */
    gint64 budget = o->running.op == WIFI_IDLE ? 500000 : 3500000;
    return receive_data(o, fd, buf, MIN(deadline, g_get_monotonic_time() + budget));
}

static const char * field(char ** lines, const char * key)
{
    for(int i = 0; lines[i]; i++)
        if(g_str_has_prefix(lines[i], key)) return lines[i] + strlen(key);
    return NULL;
}

static int number(const char * text, int fallback)
{
    if(!text || !*text) return fallback;
    char * end;
    gint64 n = g_ascii_strtoll(text, &end, 10);
    return (*end && strcmp(end, "\n")) || n < G_MININT || n > G_MAXINT ? fallback : (int)n;
}

static bool parse_bss(wlan_ap_t * ap, char ** lines)
{
    return wlan_parse_ap(ap, field(lines, "ssid="), field(lines, "flags="), number(field(lines, "freq="), 0),
                         number(field(lines, "level="), 0));
}

static bool status(observer_t * o, int fd, report_t * r)
{
    g_autofree char * buf = g_malloc(RESPONSE);
    if(request(o, fd, "STATUS", buf, G_MAXINT64) <= 0) return false;
    g_auto(GStrv) lines = g_strsplit(buf, "\n", -1);
    const char * state  = field(lines, "wpa_state=");
    if(!state || !*state) return false;
    r->current = (wlan_ap_t){0};
    if(!strcmp(state, "INTERFACE_DISABLED") || !r->info.up) {
        r->info.status = WLAN_DISABLED;
        return true;
    }
    r->info.status = WLAN_READY;
    if(strcmp(state, "COMPLETED"))
        return !strcmp(state, "INACTIVE") || !strcmp(state, "DISCONNECTED") || !strcmp(state, "SCANNING") ||
               !strcmp(state, "AUTHENTICATING") || !strcmp(state, "ASSOCIATING") || !strcmp(state, "ASSOCIATED") ||
               !strcmp(state, "4WAY_HANDSHAKE") || !strcmp(state, "GROUP_HANDSHAKE");
    if(!wlan_parse_ap(&r->current, field(lines, "ssid="), field(lines, "key_mgmt="), number(field(lines, "freq="), 0),
                      0))
        return false;
    const char * bssid = field(lines, "bssid=");
    if(bssid && request(o, fd, "BSS CURRENT MASK=1887", buf, G_MAXINT64) > 0) {
        g_auto(GStrv) bss = g_strsplit(buf, "\n", -1);
        wlan_ap_t ap;
        if(!g_strcmp0(bssid, field(bss, "bssid=")) && parse_bss(&ap, bss) && ap.length == r->current.length &&
           !memcmp(ap.raw, r->current.raw, ap.length))
            r->current = ap;
    }
    return true;
}

/* Fetch bounded BSS records individually: SCAN_RESULTS silently runs out
 * of space at 4096 bytes. MASK: ID, BSSID, frequency, level, age, flags,
 * SSID and update index. The daemon also keeps older BSS entries. */
static wlan_scan_t collect(observer_t * o, int fd, wlan_results_t * results, gint64 started)
{
    char cmd[64]          = "BSS FIRST MASK=401a87";
    g_autofree char * buf = g_malloc(RESPONSE);
    int newest            = -1;
    gint64 deadline       = g_get_monotonic_time() + 2 * G_USEC_PER_SEC;
    for(int i = 0; i < 256; i++) {
        int n = request(o, fd, cmd, buf, deadline);
        if(n < 0) return SCAN_FAILED;
        if(!n) return SCAN_COMPLETE;
        g_auto(GStrv) lines = g_strsplit(buf, "\n", -1);
        int id              = number(field(lines, "id="), -1);
        if(id < 0) return SCAN_FAILED;
        snprintf(cmd, sizeof(cmd), "BSS NEXT-%d MASK=401a87", id);
        int update = number(field(lines, "update_idx="), -1);
        int age    = number(field(lines, "age="), -1);
        if(update < 0 || age < 0) return SCAN_FAILED;
        if(update < newest || age > 1 + (g_get_monotonic_time() - started) / G_USEC_PER_SEC) continue;
        if(update > newest) {
            newest   = update;
            *results = (wlan_results_t){0};
        }
        wlan_ap_t ap;
        if(!parse_bss(&ap, lines)) continue;
        if(o->preferred && wlan_same(o->preferred, &ap) &&
           (!results->retained.length || (ap.dbm && (!results->retained.dbm || ap.dbm > results->retained.dbm))))
            results->retained = ap;
        wlan_insert(results, &ap);
    }
    results->truncated = true;
    return SCAN_COMPLETE;
}

static wlan_scan_t wait_scan(observer_t * o, int fd, int events)
{
    char expected[64];
    g_autofree char * buf = g_malloc(RESPONSE);
    if(request(o, events, "ATTACH", buf, G_MAXINT64) <= 0 || strcmp(buf, "OK\n")) return SCAN_FAILED;
    if(request(o, fd, "SCAN TYPE=ONLY use_id=1", buf, G_MAXINT64) <= 0) return SCAN_FAILED;
    int id = number(buf, -1);
    if(id < 0) return SCAN_REFUSED;
    snprintf(expected, sizeof(expected), "CTRL-EVENT-SCAN-RESULTS id=%d", id);
    gint64 deadline = g_get_monotonic_time() + SCAN_MS * 1000;
    while(receive_data(o, events, buf, deadline) > 0) {
        char * event = strchr(buf, '>');
        if(!event) continue;
        event = g_strchomp(event + 1);
        if(!strcmp(event, expected)) return SCAN_COMPLETE;
        if(g_str_has_prefix(event, "CTRL-EVENT-TERMINATING") || g_str_has_prefix(event, "CTRL-EVENT-SCAN-FAILED "))
            return SCAN_FAILED;
    }
    return g_get_monotonic_time() >= deadline ? SCAN_TIMEOUT : SCAN_FAILED;
}

static int station_request(void * context, const char * cmd, char * reply)
{
    observer_t * o = context;
#ifndef PGS_WLAN_FIXTURE
    if(!wlan_link_present(&o->link) || (!strcmp(cmd, "SAVE_CONFIG") && !wlan_prepare_save(&o->link))) return -1;
#endif
    /* ctrl_iface replies have no transaction ID. A late STATUS on the
     * original socket must never be interpreted as a rollback acknowledgement.
     * Keep each operation on the same daemon generation, not the same fd. */
    g_autofree char * path = g_build_filename(ROOT, "var/run/wpa_supplicant", o->link.name, NULL);
    int fd                 = control_socket(path);
    if(fd < 0) return -1;
    g_autofree char * net = g_build_filename(ROOT, "sys/class/net", o->link.name, NULL);
    binding_t current;
    int result = -1;
    if(binding(net, path, &current) && same_binding(&current, &o->pending.binding))
        result = request(o, fd, cmd, reply, G_MAXINT64);
    close(fd);
    return result;
}

static const char * configure(void * context, const wifi_ip_config_t * ip)
{
    observer_t * o = context;
    return wlan_link_configure(&o->link, ip);
}

static bool clear_link(void * context)
{
    observer_t * o = context;
    return wlan_link_clear(&o->link);
}

static network_ping_state_t test_link(void * context)
{
    observer_t * o = context;
    return wlan_link_test(&o->link);
}

static bool management_available(observer_t * o)
{
#ifdef PGS_WLAN_FIXTURE
    (void)o;
    g_autofree char * path = g_build_filename(ROOT, "manage", NULL);
    return g_file_test(path, G_FILE_TEST_IS_REGULAR);
#else
    return wlan_link_owned(&o->link);
#endif
}

static void manage(observer_t * o, int fd, report_t * r)
{
    o->link = (wlan_link_t){r->info.interface, r->binding.index, &o->stop_action};
    if(!management_available(o)) return;
    wlan_station_t station = {.context   = o,
                              .request   = station_request,
                              .configure = configure,
                              .clear     = clear_link,
                              .test      = test_link,
                              .cancel    = &o->stop_action,
                              .step      = &o->progress};
    if(!wlan_profiles_read(&station, &r->profiles)) return;
    if(r->current.length && !wlan_profile_find(&r->profiles, &r->current)) return;
    r->info.managed = true;
    if(o->running.op != WIFI_IDLE && o->running.op != WIFI_ENABLING) {
        if(!same_binding(&o->last.binding, &r->binding) ||
           memcmp(&o->last.profiles, &r->profiles, sizeof(r->profiles))) {
            o->error = "网络配置已变化，请重新选择";
        } else if(o->running.op == WIFI_SET_PARAM) {
            wifi_param_t param = o->running.param;
            o->error           = r->info.status != WLAN_READY
                                     ? "请先开启 WLAN"
                                     : wlan_param_write(&o->link, param, o->last.info.param[param], o->running.choice);
        } else if(o->running.op == WIFI_DISABLING) {
            g_autofree char * reply = g_malloc(RESPONSE);
            if(station_request(o, "DISCONNECT", reply) <= 0 || strcmp(reply, "OK\n") ||
               !wlan_link_power(&o->link, false, false))
                o->error = "关闭 WLAN 失败，请核对";
        } else {
            o->error          = wlan_execute(&station, &r->profiles, &o->running);
            o->ping           = station.ping;
            o->retry_password = station.retry_password;
        }
        r->info.managed = wlan_profiles_read(&station, &r->profiles);
    }
    if(o->running.op == WIFI_ENABLING) {
        g_autofree char * reply = g_malloc(RESPONSE);
        if(station_request(o, "RECONNECT", reply) <= 0 || strcmp(reply, "OK\n")) {
            o->error = "WLAN 已开启，重连失败";
            return;
        }
        /* After a manual power-off there is no lease worker. Wait for
         * supplicant to pick a saved profile, never guess by signal order. */
        bool automatic = false;
        for(int i = 0; i < r->profiles.count; i++) automatic |= r->profiles.entries[i].automatic;
        gint64 deadline = g_get_monotonic_time() + 6 * G_USEC_PER_SEC;
        while(automatic && g_get_monotonic_time() < deadline && !g_atomic_int_get(&o->stop_action)) {
            if(!status(o, fd, r)) break;
            if(r->current.length) {
                const wlan_profile_t * p = wlan_profile_find(&r->profiles, &r->current);
                if(p && p->automatic) o->error = configure(o, &p->ip);
                break;
            }
            g_usleep(180000);
        }
    }
}

static void read_link(observer_t * o, report_t * r)
{
    if(!r->info.managed) return;
    wlan_link_read(&o->link, r->values);
    if(!r->current.length) return;
    g_autofree char * reply = g_malloc(RESPONSE);
    if(station_request(o, "SIGNAL_POLL", reply) > 0) {
        g_auto(GStrv) lines = g_strsplit(reply, "\n", -1);
        int rate            = number(field(lines, "LINKSPEED="), 0);
        int dbm             = number(field(lines, "RSSI="), 0);
        if(rate > 0 && rate < 10000) r->rate = rate;
        if(dbm < 0 && dbm >= -127) r->current.dbm = dbm;
    }
}

static void probe(observer_t * o, report_t * r)
{
    wlan_observation_t * info = &r->info;
    info->status              = WLAN_UNAVAILABLE;
    g_autofree char * root    = g_build_filename(ROOT, "sys/class/net", NULL);
    g_autoptr(GDir) dir       = g_dir_open(root, 0, NULL);
    if(!dir) return;
    const char * name;
    while((name = g_dir_read_name(dir))) {
        g_autofree char * phy      = g_build_filename(root, name, "phy80211", NULL);
        g_autofree char * wireless = g_build_filename(root, name, "wireless", NULL);
        if(!g_file_test(phy, G_FILE_TEST_IS_DIR) && !g_file_test(wireless, G_FILE_TEST_IS_DIR)) continue;
        if(*info->interface) {
            *info = (wlan_observation_t){.status = WLAN_MULTIPLE};
            return;
        }
        if(strlen(name) >= sizeof(info->interface) || !g_utf8_validate(name, -1, NULL)) return;
        strcpy(info->interface, name);
    }
    if(!*info->interface) {
        info->status = WLAN_ABSENT;
        return;
    }
    g_autofree char * net = g_build_filename(root, info->interface, NULL);
    unsigned flags;
    if(!attribute(net, "flags", &flags)) return;
    info->up    = (flags & IFF_UP) != 0;
    info->radio = radio_state(net);
    if(info->radio == RADIO_SOFT_BLOCK || info->radio == RADIO_HARD_BLOCK) {
        info->status = WLAN_BLOCKED;
        return;
    }
    if(info->up) read_address(info);
    g_autofree char * path = g_build_filename(ROOT, "var/run/wpa_supplicant", info->interface, NULL);
    bool available         = binding(net, path, &r->binding);
    wlan_link_t link       = {info->interface, r->binding.index, &o->stop_action};
    if(o->running.op == WIFI_ENABLING && wlan_link_present(&link)) {
        if(r->binding.index != o->last.binding.index || (available && !same_binding(&o->last.binding, &r->binding)) ||
           !wlan_link_power(&link, true, !available)) {
            o->error = "无线启动失败，请核对接口";
            return;
        }
        for(int i = 0; i < 20; i++) {
            if(binding(net, path, &r->binding) && attribute(net, "flags", &flags) && (flags & IFF_UP)) break;
            g_usleep(100000);
        }
        available = binding(net, path, &r->binding);
        info->up  = (flags & IFF_UP) != 0;
    }
    if(!available) {
        if(errno == ENOENT) {
            info->status = WLAN_NO_CONTROL;
#ifndef PGS_WLAN_FIXTURE
            info->managed = wlan_link_present(&link) && access("/sbin/wpa_supplicant", X_OK) == 0;
#endif
        }
        return;
    }
    int fd = control_socket(path);
    if(fd < 0) return;
    bool ok = status(o, fd, r);
    if(ok) manage(o, fd, r);
    if(o->running.op != WIFI_IDLE) {
        if(!r->info.managed && !o->error) o->error = "无线控制不可用，请重新检测";
        ok       = attribute(net, "flags", &flags);
        info->up = ok && (flags & IFF_UP);
        memset(info->address, 0, sizeof(info->address));
        if(info->up) read_address(info);
        ok = ok && status(o, fd, r);
        if(ok && !o->error &&
           ((o->running.op == WIFI_DISABLING && info->up) || (o->running.op == WIFI_ENABLING && !info->up)))
            o->error = "无线开关未生效，请刷新";
    }
    if(ok && info->status == WLAN_READY && o->scanning && o->last.info.status == WLAN_READY &&
       same_binding(&o->last.binding, &r->binding)) {
        gint64 started = g_get_monotonic_time();
        int events     = control_socket(path);
        info->scan     = SCAN_FAILED;
        if(events >= 0) {
            info->scan = wait_scan(o, fd, events);
            send(events, "DETACH", 6, 0);
            close(events);
        }
        if(info->scan == SCAN_COMPLETE) info->scan = collect(o, fd, &r->results, started);
        ok          = attribute(net, "flags", &flags);
        info->up    = ok && (flags & IFF_UP);
        info->radio = radio_state(net);
        ok          = ok && info->radio != RADIO_SOFT_BLOCK && info->radio != RADIO_HARD_BLOCK && status(o, fd, r);
        memset(info->address, 0, sizeof(info->address));
        if(info->up) read_address(info);
    }
    if(ok) read_link(o, r);
    close(fd);
    binding_t after;
    if(!ok || !binding(net, path, &after) || !same_binding(&r->binding, &after)) {
        *r = (report_t){.info.status = WLAN_UNAVAILABLE};
        return;
    }
    if(info->status == WLAN_READY && info->managed) {
        for(int p = 0; p < WIFI_PARAMS; p++) info->param[p] = wlan_param_read(&o->link, p);
        if(r->current.length)
            info->tx_power = wlan_tx_power_read(&o->link, wlan_network(&r->current).channel, info->param[WIFI_TX_RATE]);
    }
    /* A successful proc write can still be ignored by the driver. */
    if(o->running.op == WIFI_SET_PARAM && !o->error && info->param[o->running.param] != o->running.choice)
        o->error = "未能确认设置，请重试";
    if(info->status == WLAN_READY && same_binding(&r->binding, &o->last.binding) && info->scan == SCAN_NONE) {
        r->results = o->last.results;
        info->scan = o->last.info.scan;
    }
    if(info->status != WLAN_READY) info->scan = SCAN_NONE;
    if(info->scan != SCAN_COMPLETE) r->results = (wlan_results_t){0};
}

static gpointer worker(gpointer context)
{
    observer_t * o = context;
    memset(&o->pending, 0, sizeof(o->pending));
#ifndef PGS_WLAN_FIXTURE
    /* Hold across association, rollback and address assignment. A manual
     * operation must not race the background lease worker on another SSID. */
    int guard = -1;
    if(o->running.op != WIFI_IDLE && o->running.op != WIFI_TEST && access("/run/pgs-radio/control", F_OK) == 0) {
        guard      = open(WLAN_RADIO_LOCK, O_WRONLY | O_CREAT | O_CLOEXEC | O_NOFOLLOW, 0600);
        gint64 end = g_get_monotonic_time() + 2 * G_USEC_PER_SEC;
        while(guard >= 0 && flock(guard, LOCK_EX | LOCK_NB)) {
            if(errno != EWOULDBLOCK || g_get_monotonic_time() >= end || g_atomic_int_get(&o->stop_action)) {
                close(guard);
                guard = -1;
                break;
            }
            g_usleep(20000);
        }
        if(guard < 0) {
            o->error   = "无线服务忙，请重试";
            o->pending = o->last;
            OPENSSL_cleanse(o->running.password, sizeof(o->running.password));
            g_atomic_int_set(&o->ready, 1);
            return NULL;
        }
        futimens(guard, NULL);
    }
#endif
    probe(o, &o->pending);
#ifndef PGS_WLAN_FIXTURE
    if(guard >= 0) {
        if(!o->error && (o->running.op == WIFI_LEAVING || o->running.op == WIFI_DISABLING)) {
            int marker = open(WLAN_RADIO_HOLD, O_WRONLY | O_CREAT | O_CLOEXEC | O_NOFOLLOW, 0600);
            if(marker >= 0)
                close(marker);
            else
                o->error = "后台暂停状态未确认";
        } else if(!o->error && (o->running.op == WIFI_JOINING || o->running.op == WIFI_ENABLING)) {
            if(unlink(WLAN_RADIO_HOLD) && errno != ENOENT) o->error = "后台恢复状态未确认";
        }
        close(guard);
    }
#endif
    OPENSSL_cleanse(o->running.password, sizeof(o->running.password));
    if(o->running.op != WIFI_IDLE && !o->pending.info.managed && !o->error) o->error = "无线状态待确认，请重新检测";
    g_atomic_int_set(&o->ready, 1);
    return NULL;
}

static int list_rows(const report_t * report, const wlan_ap_t ** rows, bool * truncated)
{
    int count = 0;
    if(report->current.length) rows[count++] = &report->current;
    *truncated = report->results.truncated;
    for(int saved = 1; saved >= 0; saved--) {
        for(int i = 0; i < report->results.count; i++) {
            const wlan_ap_t * ap = &report->results.ap[i];
            if(wlan_same(&report->current, ap) || (wlan_profile_find(&report->profiles, ap) != NULL) != saved) continue;
            if(count == WIFI_CAPACITY) {
                *truncated = true;
                break;
            }
            rows[count++] = ap;
        }
    }
    const wlan_ap_t * keep = &report->results.retained;
    if(*truncated && keep->length && count == WIFI_CAPACITY) {
        for(int i = 0; i < count; i++)
            if(wlan_same(keep, rows[i])) return count;
        rows[count - 1] = keep;
    }
    return count;
}

/* Match both the raw identity and the interface/control instance before
 * reusing a token. UI strings point only into the published copy. */
static void publish(observer_t * o, wifi_snapshot_t * w)
{
    const wlan_ap_t * next[WIFI_CAPACITY];
    wlan_observation_t info = o->pending.info;
    int count               = list_rows(&o->pending, next, &info.truncated);
    bool same               = same_binding(&o->pending.binding, &o->last.binding);
    info.binding            = same ? w->observation.binding : ++o->serial;
    for(int i = 0; i < count; i++) {
        for(int j = 0; same && j < w->network_count; j++) {
            if(!wlan_same(next[i], o->rows[j])) continue;
            info.token[i] = w->observation.token[j];
            break;
        }
        if(!info.token[i]) info.token[i] = ++o->serial;
        w->visible[i] = i;
    }
    if(!same || !wlan_same(&o->last.current, &o->pending.current)) w->ping.state = NET_PING_IDLE;
    if(o->running.op == WIFI_JOINING || o->running.op == WIFI_TEST || o->running.op == WIFI_SET_IP)
        w->ping.state = o->ping;
    if(!same || o->running.op == WIFI_JOINING) o->retry_target = o->retry_password ? o->running.target : (wlan_ap_t){0};
    o->last = o->pending;
    list_rows(&o->last, o->rows, &info.truncated);
    w->observation   = info;
    w->enabled       = info.status == WLAN_READY;
    w->connected     = o->last.current.length ? 0 : -1;
    w->network_count = w->visible_count = count;
    w->networks                         = o->networks;
    memset(w->saved, 0, sizeof(w->saved));
    memset(w->auto_join, 0, sizeof(w->auto_join));
    memset(w->ip, 0, sizeof(w->ip));
    for(int i = 0; i < count; i++) {
        o->networks[i]           = wlan_network(o->rows[i]);
        const wlan_profile_t * p = wlan_profile_find(&o->last.profiles, o->rows[i]);
        if(p) {
            w->saved[i]     = true;
            w->auto_join[i] = p->automatic;
            w->ip[i]        = p->ip;
        }
        w->observation.unsupported[i]    = !wlan_can_join(o->rows[i]);
        w->observation.reauthenticate[i] = p && wlan_same(&o->retry_target, o->rows[i]);
    }
    if(w->connected >= 0) {
        o->networks[0].ip     = w->observation.address;
        o->networks[0].mbps   = o->last.rate;
        o->networks[0].router = o->last.values[IP_ROUTER];
        o->networks[0].mask   = o->last.values[IP_MASK];
        o->networks[0].dns    = o->last.values[IP_DNS];
    }
}

static void init(wifi_snapshot_t * w)
{
    *w = (wifi_snapshot_t){
        .observation.status = WLAN_PROBING, .connected = -1, .last = -1, .context = g_new0(observer_t, 1)};
}

static void scan(wifi_snapshot_t * w)
{
    observer_t * o = w->context;
    o->requested   = true;
    w->flow.op     = WIFI_SCANNING;
}

static void submit(wifi_snapshot_t * w, wifi_operation_t op, int id, const char * password, const wifi_ip_config_t * ip,
                   bool value)
{
    observer_t * o = w->context;
    if(!w->observation.managed || w->flow.op != WIFI_IDLE || id >= w->network_count || id < -1) return;
    if(o->thread) g_atomic_int_set(&o->cancelled, 1);
    wlan_command_t * c = &o->queued;
    *c                 = (wlan_command_t){.op = op, .profile = -1, .value = value};
    if(id >= 0) {
        c->target                = *o->rows[id];
        const wlan_profile_t * p = wlan_profile_find(&o->last.profiles, &c->target);
        if(p) c->profile = p->id;
    }
    if(password) g_strlcpy(c->password, password, sizeof(c->password));
    if(ip) c->ip = *ip;
    wifi_flow_t * f = &w->flow;
    *f              = (wifi_flow_t){.op = op, .id = id};
    if(op == WIFI_JOINING) {
        f->steps[f->count++] = STEP_ASSOCIATE;
        if(w->networks[id].secure) f->steps[f->count++] = STEP_AUTH;
        f->steps[f->count++] = STEP_IP;
        f->steps[f->count++] = STEP_CHECK;
    } else
        f->steps[f->count++] = op == WIFI_TEST ? STEP_CHECK : op == WIFI_SET_IP ? STEP_IP : STEP_DISCONNECT;
}

static void set_param(wifi_snapshot_t * w, wifi_param_t param, int value)
{
    if(!w->enabled || !w->observation.managed || w->flow.op != WIFI_IDLE || value <= 0 ||
       value > wifi_param_count(param) || !w->observation.param[param] || w->observation.param[param] == value)
        return;
    observer_t * o = w->context;
    submit(w, WIFI_SET_PARAM, -1, NULL, NULL, false);
    o->queued.param  = param;
    o->queued.choice = value;
}

static void power(wifi_snapshot_t * w, bool on)
{
    submit(w, on ? WIFI_ENABLING : WIFI_DISABLING, on ? -1 : w->connected, NULL, NULL, on);
}
static void join(wifi_snapshot_t * w, int id, const char * secret)
{
    submit(w, WIFI_JOINING, id, secret, NULL, false);
}
static void leave(wifi_snapshot_t * w, int id)
{
    submit(w, WIFI_LEAVING, id, NULL, NULL, false);
}
static void forget(wifi_snapshot_t * w, int id)
{
    submit(w, WIFI_FORGETTING, id, NULL, NULL, false);
}
static void auto_join(wifi_snapshot_t * w, int id, bool on)
{
    submit(w, WIFI_SET_AUTO, id, NULL, NULL, on);
}
static void save_ip(wifi_snapshot_t * w, int id, const wifi_ip_config_t * ip)
{
    submit(w, WIFI_SET_IP, id, NULL, ip, false);
}
static void test(wifi_snapshot_t * w, int id)
{
    submit(w, WIFI_TEST, id, NULL, NULL, false);
}

static void cancel(wifi_snapshot_t * w)
{
    observer_t * o = w->context;
    if(o->queued.op != WIFI_IDLE) {
        OPENSSL_cleanse(&o->queued, sizeof(o->queued));
        w->flow = (wifi_flow_t){0};
        return;
    }
    if(o->thread && o->running.op != WIFI_IDLE) {
        if(o->running.op == WIFI_JOINING || o->running.op == WIFI_TEST) g_atomic_int_set(&o->stop_action, 1);
        return;
    }
    o->requested = false;
    if(o->thread) g_atomic_int_set(&o->cancelled, 1);
    w->flow.op = WIFI_IDLE;
}

static wifi_update_t poll_wifi(wifi_snapshot_t * w, uint32_t elapsed)
{
    (void)elapsed;
    observer_t * o       = w->context;
    gint64 now           = g_get_monotonic_time();
    wifi_update_t result = WIFI_NO_CHANGE;
    if(o->thread && g_atomic_int_get(&o->ready)) {
        g_thread_join(o->thread);
        o->thread       = NULL;
        w->poll_pending = false;
        if(!g_atomic_int_get(&o->cancelled)) {
            if(o->scanning) {
                w->flow.op = WIFI_IDLE;
                if(o->pending.info.scan == SCAN_COMPLETE) w->scan_generation++;
            }
            if(o->running.op != WIFI_IDLE) {
                w->flow    = (wifi_flow_t){0};
                w->failure = o->error;
            }
            if(o->running.op != WIFI_IDLE || o->scanning || memcmp(&o->last, &o->pending, sizeof(o->last))) {
                publish(o, w);
                result = WIFI_SNAPSHOT;
            }
        }
        o->running = (wlan_command_t){0};
        o->next    = now + 3 * G_USEC_PER_SEC;
    }
    if(o->thread && o->running.op == WIFI_JOINING) {
        int step = g_atomic_int_get(&o->progress);
        for(unsigned i = w->flow.step + 1; i < w->flow.count; i++) {
            if((int)w->flow.steps[i] == step) {
                w->flow.step = i;
                return WIFI_PROGRESS;
            }
        }
    }
    if(!o->thread && (o->requested || o->queued.op != WIFI_IDLE || now >= o->next)) {
        o->running = o->queued;
        OPENSSL_cleanse(&o->queued, sizeof(o->queued));
        o->error          = NULL;
        o->retry_password = false;
        o->ping           = NET_PING_IDLE;
        g_atomic_int_set(&o->stop_action, 0);
        g_atomic_int_set(&o->progress, STEP_ASSOCIATE);
        o->scanning  = o->requested;
        o->requested = false;
        o->preferred = NULL;
        for(int i = 0; o->scanning && i < w->network_count; i++)
            if(w->observation.token[i] == w->scan_focus) o->preferred = o->rows[i];
        g_atomic_int_set(&o->ready, 0);
        g_atomic_int_set(&o->cancelled, 0);
        o->thread = g_thread_try_new("wlan-status", worker, o, NULL);
        if(!o->thread) {
            o->next    = now + 3 * G_USEC_PER_SEC;
            o->pending = (report_t){.info.status = WLAN_UNAVAILABLE};
            if(o->running.op == WIFI_SET_PARAM) w->failure = "无法应用设置，请重试";
            w->flow = (wifi_flow_t){0};
            OPENSSL_cleanse(&o->running, sizeof(o->running));
            publish(o, w);
            return WIFI_SNAPSHOT;
        }
        w->poll_pending = true;
    }
    return result;
}

static void close_wifi(wifi_snapshot_t * w)
{
    observer_t * o = w->context;
    cancel(w);
    if(o->thread) g_thread_join(o->thread);
    OPENSSL_cleanse(o, sizeof(*o));
    g_free(o);
    w->context = NULL;
}

const wifi_backend_t device_wifi_backend = {.init          = init,
                                            .scan          = scan,
                                            .cancel        = cancel,
                                            .poll          = poll_wifi,
                                            .close         = close_wifi,
                                            .power         = power,
                                            .join          = join,
                                            .leave         = leave,
                                            .forget        = forget,
                                            .set_auto_join = auto_join,
                                            .save_ip       = save_ip,
                                            .set_param     = set_param,
                                            .test          = test};
