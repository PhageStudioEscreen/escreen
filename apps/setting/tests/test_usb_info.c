#include "settings_model.h"
#include <assert.h>
#include <arpa/inet.h>
#include <ifaddrs.h>
#include <glib/gstdio.h>
#include <string.h>
#include <unistd.h>

static settings_model_t m;
static bool stage(settings_data_t * data, setting_id_t key, uint8_t value)
{
    (void)data;
    (void)key;
    (void)value;
    assert(!"An observation must not stage a preference");
    return false;
}

static void open_category(settings_page_t page)
{
    int i = 0;
    while(i < HOME_COUNT && settings_home[i] != page) i++;
    assert(i < HOME_COUNT && settings_select(&m, i));
    assert(settings_input(&m, NAV_ENTER) && m.page == page);
}

#define GADGET "sys/kernel/config/usb_gadget/board/"
#define CFG GADGET "configs/b.1/"
#define UDC "sys/class/udc/test.usb/"

static void save(const char * path, const char * text)
{
    g_autofree char * parent = g_path_get_dirname(path);
    assert(!g_mkdir_with_parents(parent, 0700));
    assert(g_file_set_contents(path, text, -1, NULL));
}

static void remove_tree(const char * path)
{
    g_autoptr(GDir) dir = g_dir_open(path, 0, NULL);
    assert(dir);
    const char * name;
    while((name = g_dir_read_name(dir))) {
        g_autofree char * child = g_build_filename(path, name, NULL);
        if(!g_file_test(child, G_FILE_TEST_IS_SYMLINK) && g_file_test(child, G_FILE_TEST_IS_DIR))
            remove_tree(child);
        else
            assert(!g_unlink(child));
    }
    assert(!g_rmdir(path));
}

static void check_observer(void)
{
    g_autofree char * cwd  = g_get_current_dir();
    g_autofree char * root = g_dir_make_tmp("usb-info-XXXXXX", NULL);
    assert(root && !g_chdir(root));
    usb_info_t s;
    usb_observe(&s, root, NULL, false);
    assert(s.mode == USB_UNREADABLE);
    assert(!g_mkdir_with_parents("sys/class/udc", 0700));
    usb_observe(&s, root, NULL, false);
    assert(s.mode == USB_NO_UDC);
    save(UDC "state", "configured\n");
    save(UDC "current_speed", "high-speed\n");
    save(GADGET "UDC", "\n");
    usb_observe(&s, root, NULL, false);
    assert(s.mode == USB_UNBOUND);
    save(GADGET "UDC", "test.usb\n");
    save(GADGET "functions/rndis.0/ifname", "usb2\n");
    assert(!g_mkdir_with_parents(GADGET "functions/ffs.adb", 0700));
    assert(!g_mkdir_with_parents(GADGET "functions/mtp.0", 0700));
    assert(!g_mkdir_with_parents(CFG, 0700));
    assert(!symlink("../../functions/rndis.0", CFG "f1"));
    assert(!symlink("../../functions/ffs.adb", CFG "f2"));
    save("sys/class/net/usb2/carrier", "1\n");
    save("proc/net/route", "Iface Destination Gateway Flags RefCnt Use Metric Mask\nwlan0 0 0101A8C0 3 0 0 0 0\nusb2 0 "
                           "0101A8C0 3 0 0 0 00FFFFFF\n");
    struct sockaddr_in ip = {.sin_family = AF_INET}, mask = {.sin_family = AF_INET};
    assert(inet_pton(AF_INET, "192.0.2.20", &ip.sin_addr) == 1 &&
           inet_pton(AF_INET, "255.255.255.0", &mask.sin_addr) == 1);
    struct ifaddrs device = {
        .ifa_name = "usb2", .ifa_addr = (struct sockaddr *)&ip, .ifa_netmask = (struct sockaddr *)&mask};
    usb_observe(&s, root, &device, true);
    assert(s.mode == USB_OBSERVED && s.link == USB_CONFIGURED && !strcmp(s.speed, "high-speed"));
    assert(s.adb && !s.mtp && s.adb_service == USB_NO && s.adb_endpoints == USB_UNKNOWN);
    assert(s.network == USB_NET_RNDIS && s.carrier == USB_YES && s.ipv4 == USB_YES &&
           !strcmp(s.address, "192.0.2.20/24"));
    assert(s.route == USB_NO && !*s.gateway);
    save("dev/usb-ffs/adb/ep0", "");
    save("dev/usb-ffs/adb/ep1", "");
    save("proc/111/comm", "adbd\n");
    usb_observe(&s, root, NULL, true);
    assert(s.adb_service == USB_YES && s.adb_endpoints == USB_NO && s.ipv4 == USB_NO && !*s.address);
    save("dev/usb-ffs/adb/ep2", "");
    save("proc/net/route", "Iface Destination Gateway Flags RefCnt Use Metric Mask\nusb2 0 020200C0 3 0 0 30 0\nusb2 0 "
                           "010200C0 3 0 0 10 0\n");
    save("proc/112/comm", "umtprd\n");
    assert(!symlink("../../functions/mtp.0", CFG "f3"));
    usb_observe(&s, root, &device, true);
    assert(s.mtp && s.mtp_service == USB_YES && s.adb_endpoints == USB_YES);
    assert(s.route == USB_YES && !strcmp(s.gateway, "192.0.2.1"));
    m.data.usb_info = s;
    save(UDC "state", "not attached\n");
    save("sys/class/net/usb2/carrier", "0");
    usb_observe(&s, root, NULL, false);
    assert(s.link == USB_DETACHED && !*s.speed && s.carrier == USB_NO && s.ipv4 == USB_UNKNOWN);
    assert(!g_mkdir_with_parents(GADGET "configs/b.2", 0700));
    usb_observe(&s, root, NULL, false);
    assert(s.mode == USB_AMBIGUOUS && !s.adb && !*s.interface);
    assert(!g_rmdir(GADGET "configs/b.2"));
    save(UDC "state", "suspended");
    save(GADGET "functions/ecm.0/ifname", "usb3");
    assert(!symlink("../../functions/ecm.0", CFG "f4"));
    usb_observe(&s, root, &device, true);
    assert(s.network == USB_NET_MULTIPLE && s.link == USB_SUSPENDED && !*s.interface && !*s.address);
    assert(!g_unlink(CFG "f1"));
    usb_observe(&s, root, &device, true);
    assert(s.network == USB_NET_ECM && !strcmp(s.interface, "usb3") && !*s.address);
    assert(!symlink("../../functions/missing", CFG "f1"));
    usb_observe(&s, root, NULL, false);
    assert(s.mode == USB_UNREADABLE && !s.adb && !s.mtp && !*s.address);
    assert(!g_unlink(CFG "f1"));
    save("sys/kernel/config/usb_gadget/second/UDC", "second.usb");
    usb_observe(&s, root, NULL, false);
    assert(s.mode == USB_AMBIGUOUS);
    save("sys/kernel/config/usb_gadget/second/UDC", "");
    usb_observe(&s, root, NULL, false);
    assert(s.mode == USB_OBSERVED && s.adb);
    assert(!g_chdir(cwd));
    remove_tree(root);
}

int main(void)
{
    settings_backend_t backend = settings_default_backend;
    backend.bluetooth          = NULL;
    backend.stage              = stage;
    settings_init_with_backend(&m, &backend);
    open_category(PAGE_BT);
    char scratch[SETTINGS_SUMMARY_SIZE];
    assert(!strcmp(settings_summary(&m, scratch), "开发中"));
    assert(!settings_select(&m, BT_POWER));
    settings_input(&m, NAV_SCAN);
    settings_input(&m, NAV_ENTER);
    settings_tick(&m, 5000);
    assert(!m.bt.backend && !m.bt.state.context && !m.bt.state.flow.count);
    assert(settings_input(&m, NAV_BACK) && m.page == PAGE_HOME && settings_home[m.home] == PAGE_BT);
    check_observer();
    open_category(PAGE_USB);
    assert(!strcmp(settings_summary(&m, scratch), "已连接电脑"));
    settings_tick(&m, 1);
    assert(m.data.usb_watched && !m.data.request_info);
    assert(!strcmp(settings_value(&m, USB_DEBUG, scratch), "ADB 已就绪"));
    m.data.usb_info.link = USB_DETACHED;
    assert(!strcmp(settings_value(&m, USB_DEBUG, scratch), "已配置 ADB"));
    m.data.usb_info.link = USB_CONFIGURED;
    assert(settings_select(&m, USB_SHARE) && settings_input(&m, NAV_ENTER) && m.usb.detail);
    assert(!settings_select(&m, USB_POWER));
    assert(!strcmp(settings_value(&m, m.tile, scratch), "RNDIS"));
    m.data.request_info = false;
    m.data.feedback     = FEEDBACK_NONE;
    settings_input(&m, NAV_SCAN);
    assert(m.data.request_info && !m.data.feedback && m.data.usb_refresh);
    unsigned session = m.data.usb_session;
    settings_input(&m, NAV_ENTER);
    assert(m.data.usb_session == session && !m.data.feedback);
    assert(settings_tick(&m, 100) && !m.data.usb_refresh && m.usb.refresh_ms);
    assert(settings_tick(&m, 1200) && !m.usb.refresh_ms && !m.data.feedback);
    settings_input(&m, NAV_DOWN);
    assert(m.tile == USB_POWER && m.usb.detail && m.data.feedback == FEEDBACK_KEY);
    settings_input(&m, NAV_LEFT);
    assert(!m.usb.detail && m.tile == USB_POWER);
    settings_input(&m, NAV_UP);
    settings_input(&m, NAV_RIGHT);
    assert(m.usb.detail && m.tile == USB_SHARE);
    settings_input(&m, NAV_BACK);
    assert(m.page == PAGE_USB && m.tile == USB_SHARE);
    settings_input(&m, NAV_BACK);
    assert(m.page == PAGE_HOME && settings_home[m.home] == PAGE_USB);
    settings_input(&m, NAV_RIGHT);
    settings_tick(&m, 1);
    assert(!m.data.usb_watched && !m.usb.flow.count);
    return 0;
}
