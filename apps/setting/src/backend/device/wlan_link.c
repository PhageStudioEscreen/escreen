#define _GNU_SOURCE
#include "backend/device/wlan_background.h"
#include "core/ipv4.h"

#include <arpa/inet.h>
#include <errno.h>
#include <fcntl.h>
#include <ifaddrs.h>
#include <net/if.h>
#include <poll.h>
#include <signal.h>
#include <stdio.h>
#include <string.h>
#include <sys/file.h>
#include <sys/stat.h>
#include <sys/syscall.h>
#include <unistd.h>

/* The current image has one station interface. Other boards retain the
 * observer until their owner and DHCP hook have been checked. */
bool wlan_link_present(const wlan_link_t * link)
{
    return link->index && !strcmp(link->name, "wlan0") && if_nametoindex(link->name) == link->index;
}

static void private_files(gpointer unused)
{
    (void)unused;
    umask(0077);
}

static bool run(const wlan_link_t * link, char ** argv, bool background)
{
    if(!wlan_link_present(link)) return false;
    GSpawnFlags flags = G_SPAWN_STDOUT_TO_DEV_NULL | G_SPAWN_STDERR_TO_DEV_NULL;
    char * env[]      = {"PATH=/usr/sbin:/usr/bin:/sbin:/bin", "LC_ALL=C", NULL};
    if(background) return g_spawn_async("/", argv, env, flags, private_files, NULL, NULL, NULL);
    gint status;
    return g_spawn_sync("/", argv, env, flags, private_files, NULL, NULL, NULL, &status, NULL) && status == 0;
}

static bool same_argument(const char * data, gsize len, const char * arg)
{
    for(gsize i = 0; i < len; i += strlen(data + i) + 1)
        if(!strcmp(data + i, arg)) return true;
    return false;
}

/* Only the image's wlan0 lease client (or the one launched here), never
 * another adapter's DHCP process. A pidfd pins its identity across exit. */
static int owner(const char * name)
{
    g_autoptr(GDir) proc = g_dir_open("/proc", 0, NULL);
    if(!proc) return -1;
    const char * entry;
    int found = 0;
    while((entry = g_dir_read_name(proc))) {
        if(!g_ascii_isdigit(*entry)) continue;
        g_autofree char * comm    = g_build_filename("/proc", entry, "comm", NULL);
        g_autofree char * process = NULL;
        if(!g_file_get_contents(comm, &process, NULL, NULL) || strcmp(g_strchomp(process), name)) continue;
        g_autofree char * path = g_build_filename("/proc", entry, "cmdline", NULL);
        g_autofree char * cmd  = NULL;
        gsize size;
        if(!g_file_get_contents(path, &cmd, &size, NULL) || !size) continue;
        if(strcmp(strrchr(cmd, '/') ? strrchr(cmd, '/') + 1 : cmd, name)) continue;
        bool matched = false;
        for(gsize i = 0; i < size;) {
            const char * arg = cmd + i;
            i += strlen(arg) + 1;
            if(!strcmp(arg, "-iwlan0") || (!strcmp(arg, "-i") && i < size && !strcmp(cmd + i, "wlan0"))) matched = true;
        }
        if(!matched) continue;
        /* The new image tags both boot and interactive leases. A developer's
         * manually started client on the same link must not be signalled. */
        if(!strcmp(name, "udhcpc") && !same_argument(cmd, size, "/run/pgs-wlan0-dhcp.pid") &&
           !same_argument(cmd, size, "/run/pgs-wlan0-setting.pid")) {
            /* The old board started exactly this untagged client. Never
             * adopt a different command line or a client on another NIC. */
            static const char legacy[] = "udhcpc\0-i\0wlan0\0-b";
            if(!access("/usr/libexec/pgs/dhcp", X_OK) || size != sizeof(legacy) || memcmp(cmd, legacy, size)) return -1;
        }
        g_autofree char * exe      = g_build_filename("/proc", entry, "exe", NULL);
        g_autofree char * expected = g_build_filename("/sbin", name, NULL);
        struct stat actual, binary;
        if(stat(exe, &actual) || stat(expected, &binary) || actual.st_dev != binary.st_dev ||
           actual.st_ino != binary.st_ino)
            return -1;
        if(found) return -1;
        found = atoi(entry);
    }
    return found;
}

#ifdef PGS_RADIO_DAEMON
int wlan_lease_owner(void)
{
    return owner("udhcpc");
}

bool wlan_background_dhcp(const wlan_link_t * link)
{
    if(wlan_lease_owner() != 0) return false;
    return run(link, (char *[]){"/sbin/udhcpc", "-f", "-i", "wlan0", "-p", "/run/pgs-wlan0-dhcp.pid", NULL}, true);
}
#endif

static bool stop_lease(int expected_pid)
{
    int pid = owner("udhcpc");
    if(pid <= 0) return pid == 0;
    if(expected_pid && pid != expected_pid) return false;
    int fd = syscall(SYS_pidfd_open, pid, 0);
    if(fd < 0) return false;
    struct pollfd p = {.fd = fd, .events = POLLIN};
    bool ok         = owner("udhcpc") == pid && !syscall(SYS_pidfd_send_signal, fd, SIGTERM, NULL, 0) &&
              poll(&p, 1, 1500) > 0 && (p.revents & POLLIN);
    close(fd);
    return ok;
}

#ifdef PGS_RADIO_DAEMON
bool wlan_stop_stale_dhcp(const wlan_link_t * link, int expected_pid)
{
    ipv4_values_t values;
    wlan_link_read(link, values);
    /* Only retire the previous process. Never flush addresses, DNS or routes
     * on the replacement interface just because its name is the same. */
    return expected_pid > 0 && !*values[IP_ADDRESS] && wlan_link_present(link) && stop_lease(expected_pid);
}
#endif

bool wlan_link_power(const wlan_link_t * link, bool enable, bool start)
{
    if(start && (!enable || owner("wpa_supplicant") != 0)) return false;
    if(!enable && !wlan_link_clear(link)) return false;
    if(!run(link, (char *[]){"/sbin/ip", "link", "set", "dev", "wlan0", enable ? "up" : "down", NULL}, false))
        return false;
    if(!start) return true;
    return run(link,
               (char *[]){"/sbin/wpa_supplicant", "-B", "-i", "wlan0", "-c", "/etc/wpa_supplicant.conf", "-qq", NULL},
               false);
}

static bool conflict(const wlan_link_t * link, const ipv4_values_t values)
{
    struct in_addr ip, mask;
    if(inet_pton(AF_INET, values[IP_ADDRESS], &ip) != 1 || inet_pton(AF_INET, values[IP_MASK], &mask) != 1) return true;
    struct ifaddrs * list;
    if(getifaddrs(&list)) return true;
    bool overlap = false;
    for(struct ifaddrs * i = list; i; i = i->ifa_next) {
        if(!i->ifa_addr || !i->ifa_netmask || i->ifa_addr->sa_family != AF_INET || !(i->ifa_flags & IFF_UP) ||
           !strcmp(i->ifa_name, link->name))
            continue;
        uint32_t a = ((struct sockaddr_in *)i->ifa_addr)->sin_addr.s_addr;
        uint32_t m = ((struct sockaddr_in *)i->ifa_netmask)->sin_addr.s_addr;
        if(!((a ^ ip.s_addr) & mask.s_addr & m)) overlap = true;
    }
    freeifaddrs(list);
    return overlap;
}

static int resolver(int flags)
{
    char path[64] = {0};
    ssize_t len   = readlink("/etc/resolv.conf", path, sizeof(path) - 1);
    if(len <= 0 || (strcmp(path, "../tmp/resolv.conf") && strcmp(path, "/tmp/resolv.conf"))) return -1;
    int fd = open("/tmp/resolv.conf", flags | O_NOFOLLOW | O_CLOEXEC | O_NONBLOCK, 0644);
    if(fd < 0) return -1;
    struct stat st;
    if(fstat(fd, &st) || !S_ISREG(st.st_mode) || st.st_uid || st.st_nlink != 1 || st.st_size > 16384) {
        close(fd);
        return -1;
    }
    return fd;
}

void wlan_link_read(const wlan_link_t * link, ipv4_values_t values)
{
    memset(values, 0, sizeof(ipv4_values_t));
    if(!wlan_link_present(link)) return;
    struct ifaddrs * list;
    if(!getifaddrs(&list)) {
        for(struct ifaddrs * i = list; i; i = i->ifa_next) {
            if(!i->ifa_addr || !i->ifa_netmask || i->ifa_addr->sa_family != AF_INET || strcmp(i->ifa_name, link->name))
                continue;
            inet_ntop(AF_INET, &((struct sockaddr_in *)i->ifa_addr)->sin_addr, values[IP_ADDRESS], 16);
            inet_ntop(AF_INET, &((struct sockaddr_in *)i->ifa_netmask)->sin_addr, values[IP_MASK], 16);
            break;
        }
        freeifaddrs(list);
    }
    FILE * routes = fopen("/proc/net/route", "re");
    if(routes) {
        char buf[384], iface[16];
        unsigned dst, gw, flags;
        while(fgets(buf, sizeof(buf), routes)) {
            if(sscanf(buf, "%15s %x %x %x", iface, &dst, &gw, &flags) == 4 && !strcmp(iface, link->name) && !dst &&
               gw && (flags & 1)) {
                inet_ntop(AF_INET, &gw, values[IP_ROUTER], 16);
                break;
            }
        }
        fclose(routes);
    }
    int fd = resolver(O_RDONLY);
    if(fd < 0) return;
    FILE * fp = fdopen(fd, "r");
    if(!fp) {
        close(fd);
        return;
    }
    char line[256], dns[16];
    while(fgets(line, sizeof(line), fp)) {
        if(sscanf(line, "nameserver %15s", dns) == 1 && g_str_has_suffix(g_strchomp(line), "# wlan0") &&
           !ipv4_set_field(values, IP_DNS, dns))
            break;
    }
    fclose(fp);
}

/* Follow the SDK's per-interface DNS convention, keeping other links'
 * entries intact. Replace the temporary resolver atomically. */
static bool dns_update_locked(const char * dns)
{
    int fd = resolver(O_RDONLY | O_CREAT);
    if(fd < 0) return false;
    g_autofree char * data = g_malloc(16385);
    ssize_t n              = read(fd, data, 16384);
    close(fd);
    if(n < 0) return false;
    data[n]                 = 0;
    g_auto(GStrv) lines     = g_strsplit(data, "\n", -1);
    g_autoptr(GString) next = g_string_new(NULL);
    for(int i = 0; lines[i]; i++)
        if(*lines[i] && !g_str_has_suffix(lines[i], "# wlan0")) g_string_append_printf(next, "%s\n", lines[i]);
    if(dns) g_string_append_printf(next, "nameserver %s # wlan0\n", dns);
    return !strcmp(data, next->str) || g_file_set_contents("/tmp/resolv.conf", next->str, next->len, NULL);
}

/* Boot association and DHCP renewals can race a manual connection. The
 * locks live in /run; old firmware without the startup hook still works. */
static int network_lock(const char * path)
{
    int fd = open(path, O_CREAT | O_WRONLY | O_CLOEXEC | O_NOFOLLOW, 0600);
    if(fd < 0) return -1;
    gint64 until = g_get_monotonic_time() + 2 * G_USEC_PER_SEC;
    while(flock(fd, LOCK_EX | LOCK_NB)) {
        if(errno != EWOULDBLOCK || g_get_monotonic_time() >= until) {
            close(fd);
            return -1;
        }
        g_usleep(20000);
    }
    return fd;
}

static bool dns_update(const char * dns)
{
    int fd = network_lock("/run/pgs-resolver.lock");
    if(fd < 0) return false;
    bool ok = dns_update_locked(dns);
    close(fd);
    return ok;
}

static bool claim_address(void)
{
    int fd = network_lock("/run/pgs-wlan0.lock");
    if(fd < 0) return false;
    bool ok = !unlink("/run/pgs-wlan0.auto") || errno == ENOENT;
    close(fd);
    return ok;
}

static void cidr(const ipv4_values_t v, char address[24])
{
    struct in_addr mask = {0};
    inet_pton(AF_INET, v[IP_MASK], &mask);
    snprintf(address, 24, "%.15s/%u", v[IP_ADDRESS], (unsigned)__builtin_popcount(mask.s_addr));
}

bool wlan_link_clear(const wlan_link_t * link)
{
    if(!wlan_link_present(link) || !claim_address() || !stop_lease(0)) return false;
    ipv4_values_t old;
    wlan_link_read(link, old);
    if(*old[IP_ROUTER] &&
       !run(link, (char *[]){"/sbin/ip", "route", "del", "default", "via", old[IP_ROUTER], "dev", "wlan0", NULL},
            false))
        return false;
    if(*old[IP_ADDRESS]) {
        char addr[24];
        cidr(old, addr);
        if(!run(link, (char *[]){"/sbin/ip", "addr", "del", addr, "dev", "wlan0", NULL}, false)) return false;
    }
    return !*old[IP_DNS] || dns_update(NULL);
}

const char * wlan_link_configure(const wlan_link_t * link, const wifi_ip_config_t * ip)
{
    int field;
    if(ip->manual && (ipv4_validate_static(ip->value, &field) || conflict(link, ip->value)))
        return "IP 地址与其他接口冲突";
    if(g_atomic_int_get(link->cancel)) return "操作已取消";
    if(!wlan_link_clear(link)) return "原网络地址未释放";
    if(ip->manual) {
        char addr[24];
        cidr(ip->value, addr);
        if(!run(link, (char *[]){"/sbin/ip", "addr", "add", addr, "dev", "wlan0", NULL}, false) ||
           !run(link,
                (char *[]){"/sbin/ip", "route", "add", "default", "via", (char *)ip->value[IP_ROUTER], "dev", "wlan0",
                           "metric", "600", NULL},
                false) ||
           !dns_update(ip->value[IP_DNS])) {
            wlan_link_clear(link);
            return "静态 IP 应用失败";
        }
    } else {
        if(!run(link,
                (char *[]){"/sbin/udhcpc", "-i", "wlan0", "-p", "/run/pgs-wlan0-setting.pid", "-n", "-t", "4", "-T",
                           "2", NULL},
                true))
            return "无法启动 DHCP";
    }
    gint64 until = g_get_monotonic_time() + (ip->manual ? 1 : 10) * G_USEC_PER_SEC;
    do {
        ipv4_values_t now;
        wlan_link_read(link, now);
        if(g_atomic_int_get(link->cancel)) break;
        if(*now[IP_ADDRESS] && *now[IP_MASK]) {
            if(conflict(link, now)) {
                wlan_link_clear(link);
                return "IP 地址与其他接口冲突";
            }
            if(!ip->manual) return NULL;
            if(ipv4_values_equal(ip->value, now)) {
                /* Static links write DNS directly, without the DHCP resolver hook. */
                if(!access("/usr/libexec/pgs/ntp-online", X_OK))
                    run(link, (char *[]){"/usr/libexec/pgs/ntp-online", NULL}, true);
                return NULL;
            }
        }
        g_usleep(150000);
    } while(g_get_monotonic_time() < until);
    wlan_link_clear(link);
    return g_atomic_int_get(link->cancel) ? "操作已取消" : ip->manual ? "静态地址未生效" : "未获得有效 DHCP 地址";
}

network_ping_state_t wlan_link_test(const wlan_link_t * link)
{
    if(g_atomic_int_get(link->cancel)) return NET_PING_IDLE;
    bool ok =
        run(link, (char *[]){"/bin/ping", "-I", "wlan0", "-c", "1", "-W", "2", "-w", "3", "223.5.5.5", NULL}, false);
    if(g_atomic_int_get(link->cancel)) return NET_PING_IDLE;
    return ok ? NET_PING_ONLINE : NET_PING_NO_REPLY;
}

bool wlan_link_owned(const wlan_link_t * link)
{
    if(!wlan_link_present(link)) return false;
    int pid = owner("wpa_supplicant");
    if(pid <= 0) return false;
    g_autofree char * path = g_strdup_printf("/proc/%d/cmdline", pid);
    g_autofree char * cmd  = NULL;
    gsize size;
    return g_file_get_contents(path, &cmd, &size, NULL) && same_argument(cmd, size, "/etc/wpa_supplicant.conf");
}

bool wlan_prepare_save(const wlan_link_t * link)
{
    struct stat config;
    if(!wlan_link_owned(link) || lstat("/etc/wpa_supplicant.conf", &config) || !S_ISREG(config.st_mode) ||
       config.st_uid || config.st_nlink != 1 || (config.st_mode & 0022))
        return false;
    /* The SDK's supplicant writes a sibling .tmp then renames it. Force
     * owner-only permissions even when started by init with umask 022. */
    int fd = open("/etc/wpa_supplicant.conf.tmp", O_WRONLY | O_CREAT | O_CLOEXEC | O_NOFOLLOW | O_NONBLOCK, 0600);
    if(fd < 0) return false;
    struct stat st;
    bool ok = fstat(fd, &st) == 0 && S_ISREG(st.st_mode) && !st.st_uid && st.st_nlink == 1 && !fchmod(fd, 0600);
    close(fd);
    return ok;
}
