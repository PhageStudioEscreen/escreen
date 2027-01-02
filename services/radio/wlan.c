#define _GNU_SOURCE
#include "wlan.h"
#include "backend/device/wlan_background.h"
#include "core/ipv4.h"

#include <fcntl.h>
#include <net/if.h>
#include <poll.h>
#include <sys/file.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/un.h>
#include <unistd.h>

/* wpa_supplicant already handles association, disabled profiles and manual
 * DISCONNECT. Never issue RECONNECT/SELECT_NETWORK or read passwords here. */
typedef struct
{
    unsigned index;
    int id;
    int dhcp_pid;
    bool tracking;
    char address[16];
    struct timespec manual;
} lease_t;

static const char * field(char ** lines, const char * key)
{
    for(int i = 0; lines[i]; ++i)
        if(g_str_has_prefix(lines[i], key)) return lines[i] + strlen(key);
    return NULL;
}

static bool automatic(const char * tag, wifi_ip_config_t * ip)
{
    /* Older PGS images used untagged saved networks with DHCP. */
    if(!tag || !*tag) return true;
    g_auto(GStrv) parts = g_strsplit(tag, ":", -1);
    unsigned count      = g_strv_length(parts);
    if((count != 3 && count != 7) || strcmp(parts[0], "pgs1") || strcmp(parts[2], "1") ||
       (strcmp(parts[1], "psk") && strcmp(parts[1], "mixed") && strcmp(parts[1], "open")))
        return false;
    ip->manual = count == 7;
    if(!ip->manual) return true;
    for(int i = 0; i < IP_FIELDS; i++)
        if(ipv4_set_field(ip->value, i, parts[3 + i])) return false;
    int invalid;
    return !ipv4_validate_static(ip->value, &invalid);
}

static void reconcile(lease_t * lease, const wlan_link_t * link, const char * status)
{
    g_auto(GStrv) lines = g_strsplit(status, "\n", -1);
    const char * state  = field(lines, "wpa_state=");
    if(!state) return;
    bool connected = !strcmp(state, "COMPLETED");
    int id         = -1;
    if(connected) {
        const char * text = field(lines, "id=");
        if(!text || !*text || text[strspn(text, "0123456789")]) return;
        gint64 number = g_ascii_strtoll(text, NULL, 10);
        if(number > G_MAXINT) return;
        id = (int)number;
    } else if(strcmp(state, "DISCONNECTED") && strcmp(state, "INACTIVE") && strcmp(state, "INTERFACE_DISABLED") &&
              strcmp(state, "SCANNING"))
        return;

    int owner = wlan_lease_owner();
    if(owner < 0) {
        lease->tracking = false;
        return;
    }
    ipv4_values_t actual;
    wlan_link_read(link, actual);
    if(lease->tracking && lease->index != link->index) {
        /* USB re-enumeration can leave udhcpc bound to the vanished ifindex.
         * Never clear an address or a new owner's lease on its replacement. */
        if(owner > 0 && owner == lease->dhcp_pid && !*actual[IP_ADDRESS]) {
            if(!wlan_stop_stale_dhcp(link, owner)) return;
            wlan_link_read(link, actual);
            owner = wlan_lease_owner();
        }
        lease->tracking = false;
    }
    if(lease->tracking && lease->id != id) {
        /* Only release a known lease or our exact previous static address. */
        if((owner || (*lease->address && !strcmp(lease->address, actual[IP_ADDRESS]))) && !wlan_link_clear(link))
            return;
        lease->tracking = false;
        wlan_link_read(link, actual);
        owner = wlan_lease_owner();
    }
    if(!connected) return;
    wifi_ip_config_t ip = {0};
    if(!automatic(field(lines, "id_str="), &ip)) return;
    if(owner < 0) return;
    if(!owner && *actual[IP_ADDRESS] && (!ip.manual || !ipv4_values_equal(ip.value, actual))) return;
    if(!owner && !*actual[IP_ADDRESS]) {
        if(ip.manual) {
            if(wlan_link_configure(link, &ip)) return;
        } else {
            if(!wlan_background_dhcp(link)) return;
            owner = wlan_lease_owner();
        }
    }
    lease->tracking = true;
    lease->index    = link->index;
    lease->id       = id;
    lease->dhcp_pid = ip.manual ? 0 : owner;
    g_strlcpy(lease->address, ip.manual ? ip.value[IP_ADDRESS] : actual[IP_ADDRESS], sizeof(lease->address));
}

#ifndef PGS_RADIO_WLAN_TEST
static int control(void)
{
    struct sockaddr_un addr = {.sun_family = AF_UNIX, .sun_path = "/var/run/wpa_supplicant/wlan0"};
    struct stat st;
    if(lstat(addr.sun_path, &st) || !S_ISSOCK(st.st_mode) || st.st_uid) return -1;
    int fd = socket(AF_UNIX, SOCK_DGRAM | SOCK_CLOEXEC | SOCK_NONBLOCK, 0);
    int on = 1, off = 0;
    if(fd < 0) return -1;
    if(setsockopt(fd, SOL_SOCKET, SO_PASSCRED, &on, sizeof(on)) ||
       connect(fd, (struct sockaddr *)&addr, sizeof(addr)) ||
       setsockopt(fd, SOL_SOCKET, SO_PASSCRED, &off, sizeof(off))) {
        close(fd);
        return -1;
    }
    return fd;
}

static void refresh(lease_t * lease, int guard)
{
    gint cancel      = 0;
    wlan_link_t link = {"wlan0", if_nametoindex("wlan0"), &cancel};
    if(!access(WLAN_RADIO_HOLD, F_OK)) {
        lease->tracking = false;
        return;
    }
    if(!link.index) return;
    if(!wlan_link_owned(&link)) {
        /* Only the PGS init script that requested an instance may recover
         * it. It checks the enable flag and any existing controller again. */
        static gint64 retry_after;
        gint64 now = g_get_monotonic_time();
        if(now >= retry_after && !access("/run/pgs-wlan0.enabled", F_OK)) {
            char * argv[] = {"/etc/init.d/S99wpa-supplicant", "recover", NULL};
            g_spawn_async("/", argv, NULL, G_SPAWN_STDOUT_TO_DEV_NULL | G_SPAWN_STDERR_TO_DEV_NULL, NULL, NULL, NULL,
                          NULL);
            retry_after = now + 30000000;
        }
        return;
    }
    struct stat st;
    if(fstat(guard, &st)) return;
    if(st.st_mtim.tv_sec != lease->manual.tv_sec || st.st_mtim.tv_nsec != lease->manual.tv_nsec) {
        lease->tracking = false;
        lease->manual   = st.st_mtim;
    }
    int fd = control();
    if(fd < 0) return;
    struct pollfd wait = {.fd = fd, .events = POLLIN};
    if(send(fd, "STATUS", 6, MSG_NOSIGNAL) == 6 && poll(&wait, 1, 350) > 0) {
        g_autofree char * status = g_malloc(4096);
        ssize_t n                = recv(fd, status, 4095, MSG_TRUNC);
        if(n > 0 && n <= 4095 && !memchr(status, 0, n)) {
            status[n] = 0;
            reconcile(lease, &link, status);
        }
    }
    close(fd);
}

/* Wake on link changes. Periodic STATUS covers missed events, late USB
 * adapters, a replaced control socket and an exited DHCP client. */
gpointer radio_wlan(gpointer quit)
{
    lease_t lease = {0};
    int guard     = open(WLAN_RADIO_LOCK, O_WRONLY | O_NOFOLLOW | O_CLOEXEC | O_CREAT, 0600);
    if(guard < 0) return NULL;
    int events  = -1;
    gint64 next = 0;
    while(!g_cancellable_is_cancelled(quit)) {
        gint64 now = g_get_monotonic_time();
        if(now >= next) {
            if(events < 0) {
                events = control();
                if(events >= 0 && send(events, "ATTACH", 6, MSG_NOSIGNAL) != 6) {
                    close(events);
                    events = -1;
                }
            }
            if(!flock(guard, LOCK_EX | LOCK_NB)) {
                refresh(&lease, guard);
                flock(guard, LOCK_UN);
                next = now + 5000000;
            } else
                next = now + 500000;
        }
        struct pollfd wait = {.fd = events, .events = POLLIN};
        if(poll(&wait, 1, 500) <= 0) continue;
        char event[512];
        ssize_t n = recv(events, event, sizeof(event) - 1, 0);
        if(n > 0) {
            event[n] = 0;
            if(strstr(event, "CTRL-EVENT-CONNECTED") || strstr(event, "CTRL-EVENT-DISCONNECTED")) next = 0;
            if(!strstr(event, "CTRL-EVENT-TERMINATING") && !g_str_has_prefix(event, "FAIL")) continue;
        }
        close(events);
        events = -1;
    }
    if(events >= 0) {
        send(events, "DETACH", 6, MSG_NOSIGNAL);
        close(events);
    }
    close(guard);
    return NULL;
}
#endif
