#include "backend/usb_info.h"

#include <arpa/inet.h>
#include <glib.h>
#include <ifaddrs.h>
#include <net/route.h>
#include <stdio.h>
#include <string.h>
#include <sys/stat.h>

/* These attributes are single ASCII lines. A successful empty read of UDC
 * means unbound, unlike a missing or inaccessible file. */
static bool attribute(const char * dir, const char * name, char * value, size_t size)
{
    g_autofree char * path = g_build_filename(dir, name, NULL);
    FILE * f               = fopen(path, "re");
    if(!f) return false;
    size_t n = fread(value, 1, size, f);
    bool ok  = !ferror(f) && n < size && !memchr(value, 0, n);
    fclose(f);
    if(!ok) {
        *value = 0;
        return false;
    }
    value[n] = 0;
    g_strchomp(value);
    return true;
}

static bool valid_name(const char * s)
{
    return *s && strcmp(s, ".") && strcmp(s, "..") &&
           strspn(s, "0123456789abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ_.-") == strlen(s);
}

static usb_link_t link_state(const char * s)
{
    if(!strcmp(s, "not attached")) return USB_DETACHED;
    if(!strcmp(s, "configured")) return USB_CONFIGURED;
    if(!strcmp(s, "suspended")) return USB_SUSPENDED;
    if(!strcmp(s, "attached") || !strcmp(s, "powered") || !strcmp(s, "default") || !strcmp(s, "addressed"))
        return USB_ENUMERATING;
    return USB_LINK_UNKNOWN;
}

static void services(usb_info_t * out, const char * root)
{
    g_autofree char * path = g_build_filename(root, "proc", NULL);
    g_autoptr(GDir) proc   = g_dir_open(path, 0, NULL);
    if(proc) {
        out->adb_service = out->mtp_service = USB_NO;
        const char * pid;
        while((pid = g_dir_read_name(proc))) {
            if(strspn(pid, "0123456789") != strlen(pid)) continue;
            g_autofree char * dir = g_build_filename(path, pid, NULL);
            char name[64];
            if(!attribute(dir, "comm", name, sizeof(name))) continue;
            if(!strcmp(name, "adbd")) out->adb_service = USB_YES;
            if(!strcmp(name, "mtp-server") || !strcmp(name, "umtprd")) out->mtp_service = USB_YES;
        }
    }
    g_autofree char * adb     = g_build_filename(root, "dev/usb-ffs/adb", NULL);
    g_autoptr(GDir) endpoints = g_dir_open(adb, 0, NULL);
    if(!endpoints) return;
    out->adb_endpoints = USB_YES;
    for(int i = 0; i <= 2; i++) {
        g_autofree char * ep = g_strdup_printf("%s/ep%d", adb, i);
        if(!g_file_test(ep, G_FILE_TEST_EXISTS)) out->adb_endpoints = USB_NO;
    }
}

static void network(usb_info_t * out, const char * root, const struct ifaddrs * addresses, bool known)
{
    const char * name = out->interface;
    if(!*name) return;
    g_autofree char * dir = g_build_filename(root, "sys/class/net", name, NULL);
    char carrier[8];
    if(attribute(dir, "carrier", carrier, sizeof(carrier)))
        out->carrier = !strcmp(carrier, "1") ? USB_YES : !strcmp(carrier, "0") ? USB_NO : USB_UNKNOWN;
    if(known) out->ipv4 = USB_NO;
    for(const struct ifaddrs * i = addresses; i; i = i->ifa_next) {
        if(!i->ifa_addr || !i->ifa_netmask || i->ifa_addr->sa_family != AF_INET || strcmp(i->ifa_name, name)) continue;
        char ip[INET_ADDRSTRLEN];
        uint32_t mask = ntohl(((const struct sockaddr_in *)i->ifa_netmask)->sin_addr.s_addr);
        if((~mask & (~mask + 1)) ||
           !inet_ntop(AF_INET, &((const struct sockaddr_in *)i->ifa_addr)->sin_addr, ip, sizeof(ip)))
            continue;
        g_snprintf(out->address, sizeof(out->address), "%s/%d", ip, __builtin_popcount(mask));
        out->ipv4 = USB_YES;
        break;
    }
    /* Only the main table's default route for this exact function. Never
     * substitute wlan0's gateway or infer Internet access from a carrier. */
    g_autofree char * path = g_build_filename(root, "proc/net/route", NULL);
    FILE * file            = fopen(path, "re");
    if(!file) return;
    char line[384], iface[16];
    unsigned best = G_MAXUINT;
    while(fgets(line, sizeof(line), file)) {
        unsigned dst, gw, flags, metric, mask;
        if(g_str_has_prefix(line, "Iface")) out->route = USB_NO;
        if(sscanf(line, "%15s %x %x %x %*u %*u %u %x", iface, &dst, &gw, &flags, &metric, &mask) != 6 ||
           strcmp(iface, name) || dst || mask || !(flags & RTF_UP) || (flags & RTF_REJECT) || metric >= best)
            continue;
        best            = metric;
        out->route      = USB_YES;
        out->gateway[0] = 0;
        if(gw) inet_ntop(AF_INET, &gw, out->gateway, sizeof(out->gateway));
    }
    fclose(file);
}

/* Unlinked function directories are only capabilities. A configuration
 * symlink must resolve to an instance belonging to this gadget. */
static bool functions(usb_info_t * out, const char * gadget, const char * config)
{
    g_autoptr(GDir) dir = g_dir_open(config, 0, NULL);
    if(!dir) return false;
    const char * name;
    while((name = g_dir_read_name(dir))) {
        g_autofree char * path = g_build_filename(config, name, NULL);
        struct stat st;
        if(lstat(path, &st)) return false;
        if(!S_ISLNK(st.st_mode)) continue;
        g_autofree char * target = g_file_read_link(path, NULL);
        if(!target) return false;
        g_autofree char * id = g_path_get_basename(target);
        if(!valid_name(id)) return false;
        g_autofree char * instance = g_build_filename(gadget, "functions", id, NULL);
        struct stat expected;
        if(stat(path, &st) || !S_ISDIR(st.st_mode) || stat(instance, &expected) || st.st_dev != expected.st_dev ||
           st.st_ino != expected.st_ino)
            return false;
        if(!strcmp(id, "ffs.adb")) out->adb = true;
        if(!strcmp(id, "ffs.mtp") || g_str_has_prefix(id, "mtp.")) out->mtp = true;
        if(g_str_has_prefix(id, "rndis.") || g_str_has_prefix(id, "ecm.")) {
            if(out->network != USB_NET_NONE) {
                out->network      = USB_NET_MULTIPLE;
                out->interface[0] = 0;
                continue;
            }
            out->network = g_str_has_prefix(id, "rndis.") ? USB_NET_RNDIS : USB_NET_ECM;
            if(!attribute(instance, "ifname", out->interface, sizeof(out->interface)) || !valid_name(out->interface))
                out->interface[0] = 0;
        }
    }
    return true;
}

static usb_observation_t sample(usb_info_t * out, const char * root, const struct ifaddrs * addresses, bool known)
{
    g_autofree char * udc       = g_build_filename(root, "sys/class/udc", NULL);
    g_autoptr(GDir) controllers = g_dir_open(udc, 0, NULL);
    if(!controllers) return USB_UNREADABLE;
    if(!g_dir_read_name(controllers)) return USB_NO_UDC;
    g_autofree char * base  = g_build_filename(root, "sys/kernel/config/usb_gadget", NULL);
    g_autoptr(GDir) gadgets = g_dir_open(base, 0, NULL);
    if(!gadgets) return USB_UNREADABLE;
    g_autofree char * gadget = NULL;
    const char * id;
    while((id = g_dir_read_name(gadgets))) {
        g_autofree char * dir = g_build_filename(base, id, NULL);
        char name[sizeof(out->controller)];
        if(!attribute(dir, "UDC", name, sizeof(name))) return USB_UNREADABLE;
        if(!*name) continue;
        if(gadget) return USB_AMBIGUOUS;
        if(!valid_name(name)) return USB_UNREADABLE;
        gadget = g_steal_pointer(&dir);
        g_strlcpy(out->controller, name, sizeof(out->controller));
    }
    if(!gadget) return USB_UNBOUND;
    g_autofree char * controller = g_build_filename(udc, out->controller, NULL);
    char state[40];
    if(!attribute(controller, "state", state, sizeof(state))) return USB_UNREADABLE;
    out->link = link_state(state);
    if(out->link != USB_DETACHED && attribute(controller, "current_speed", out->speed, sizeof(out->speed)) &&
       !valid_name(out->speed))
        out->speed[0] = 0;
    g_autofree char * configs = g_build_filename(gadget, "configs", NULL);
    g_autoptr(GDir) entries   = g_dir_open(configs, 0, NULL);
    if(!entries || !(id = g_dir_read_name(entries))) return USB_UNREADABLE;
    g_autofree char * config = g_build_filename(configs, id, NULL);
    if(g_dir_read_name(entries)) return USB_AMBIGUOUS;
    if(!functions(out, gadget, config)) return USB_UNREADABLE;
    services(out, root);
    network(out, root, addresses, known);
    char bound[sizeof(out->controller)], after[sizeof(state)];
    if(!attribute(gadget, "UDC", bound, sizeof(bound)) || strcmp(bound, out->controller) ||
       !attribute(controller, "state", after, sizeof(after)) || strcmp(after, state))
        return USB_UNREADABLE;
    return USB_OBSERVED;
}

void usb_observe(usb_info_t * out, const char * root, const struct ifaddrs * addresses, bool known)
{
    usb_info_t snapshot      = {0};
    usb_observation_t result = sample(&snapshot, root, addresses, known);
    snapshot.mode            = result;
    *out                     = result == USB_OBSERVED ? snapshot : (usb_info_t){.mode = result};
}

void device_usb_read(usb_info_t * out)
{
    struct ifaddrs * addresses = NULL;
    bool known                 = getifaddrs(&addresses) == 0;
    usb_observe(out, "/", addresses, known);
    if(known) freeifaddrs(addresses);
}
