/* Never link host network mutation functions into the fixture. */
#include "backend/device/wlan_link.h"
#include <assert.h>
#include <string.h>

static bool assigned;
static wifi_ip_config_t current;

bool wlan_link_power(const wlan_link_t * link, bool enable, bool start)
{
    (void)start;
    assert(!strcmp(link->name, "test7"));
    return g_file_set_contents("sys/class/net/test7/flags", enable ? "0x1003" : "0x1002", -1, NULL);
}

void wlan_link_read(const wlan_link_t * link, ipv4_values_t values)
{
    assert(!strcmp(link->name, "test7"));
    if(!assigned) return;
    if(current.manual)
        memcpy(values, current.value, sizeof(current.value));
    else {
        strcpy(values[IP_ADDRESS], "192.0.2.10");
        strcpy(values[IP_ROUTER], "192.0.2.1");
        strcpy(values[IP_MASK], "255.255.255.0");
        strcpy(values[IP_DNS], "192.0.2.1");
    }
}

bool wlan_link_clear(const wlan_link_t * link)
{
    assert(!strcmp(link->name, "test7"));
    assigned = false;
    return g_file_set_contents("address", "", -1, NULL);
}

const char * wlan_link_configure(const wlan_link_t * link, const wifi_ip_config_t * ip)
{
    assert(!strcmp(link->name, "test7"));
    if(g_file_test("reject-address", G_FILE_TEST_EXISTS)) return "地址无效";
    current  = *ip;
    assigned = true;
    assert(g_file_set_contents("address", ip->manual ? ip->value[IP_ADDRESS] : "192.0.2.10", -1, NULL));
    return NULL;
}

network_ping_state_t wlan_link_test(const wlan_link_t * link)
{
    assert(!strcmp(link->name, "test7"));
    return NET_PING_NO_REPLY;
}

bool wlan_link_present(const wlan_link_t * link)
{
    return !strcmp(link->name, "test7") && link->index > 0;
}
