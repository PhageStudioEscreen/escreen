#define PGS_RADIO_WLAN_TEST
#include "wlan.c"
#include <assert.h>

static int dhcp, clears, configured, owner, retired;
static ipv4_values_t current;
int wlan_lease_owner(void)
{
    return owner;
}
void wlan_link_read(const wlan_link_t * link, ipv4_values_t values)
{
    assert(!strcmp(link->name, "wlan0"));
    memcpy(values, current, sizeof(current));
}
bool wlan_link_clear(const wlan_link_t * link)
{
    assert(link->index == 7);
    owner = 0;
    memset(current, 0, sizeof(current));
    clears++;
    return true;
}
bool wlan_stop_stale_dhcp(const wlan_link_t * link, int expected_pid)
{
    assert(link->index == 8 && owner == expected_pid && owner > 0 && !*current[IP_ADDRESS]);
    owner = 0;
    retired++;
    return true;
}
bool wlan_background_dhcp(const wlan_link_t * link)
{
    assert(!owner && (link->index == 7 || link->index == 8));
    owner = 10;
    dhcp++;
    return true;
}
const char * wlan_link_configure(const wlan_link_t * link, const wifi_ip_config_t * ip)
{
    assert(link->index == 7 && ip->manual);
    memcpy(current, ip->value, sizeof(current));
    configured++;
    return NULL;
}

int main(void)
{
    lease_t lease      = {0};
    wlan_link_t link   = {.name = "wlan0", .index = 7};
    const char * saved = "wpa_state=COMPLETED\nid=1\nid_str=pgs1:psk:1\n";
    const char * fixed = "wpa_state=COMPLETED\nid=2\nid_str=pgs1:open:1:192.0.2.4:192.0.2.1:255.255.255.0:192.0.2.1\n";
    reconcile(&lease, &link, "wpa_state=COMPLETED\nid=2\nid_str=pgs1:psk:0\n");
    reconcile(&lease, &link, "wpa_state=COMPLETED\nid=2\nid_str=pgs1:psk:1:invalid\n");
    reconcile(&lease, &link, "wpa_state=DISCONNECTED\n");
    assert(!dhcp && !clears && !configured);
    reconcile(&lease, &link, saved);
    reconcile(&lease, &link, saved);
    assert(dhcp == 1 && !clears);
    reconcile(&lease, &link, "wpa_state=DISCONNECTED\n");
    reconcile(&lease, &link, "wpa_state=DISCONNECTED\n");
    assert(clears == 1 && dhcp == 1);
    reconcile(&lease, &link, saved);
    assert(dhcp == 2);
    reconcile(&lease, &link, fixed);
    reconcile(&lease, &link, fixed);
    assert(clears == 2 && configured == 1);
    assert(!strcmp(current[IP_ADDRESS], "192.0.2.4"));
    reconcile(&lease, &link, "wpa_state=DISCONNECTED\n");
    assert(clears == 3);
    owner = -1;
    reconcile(&lease, &link, saved);
    reconcile(&lease, &link, "wpa_state=DISCONNECTED\n");
    assert(dhcp == 2 && clears == 3);
    owner = 0;
    strcpy(current[IP_ADDRESS], "192.0.2.8");
    reconcile(&lease, &link, fixed);
    reconcile(&lease, &link, "wpa_state=DISCONNECTED\n");
    assert(clears == 3 && configured == 1);

    /* Same SSID and profile, but a USB replug replaced the network interface.
     * The old DHCP process is alive and cannot serve the new ifindex. */
    memset(current, 0, sizeof(current));
    reconcile(&lease, &link, saved);
    reconcile(&lease, &link, saved);
    link.index = 8;
    reconcile(&lease, &link, saved);
    reconcile(&lease, &link, saved);
    assert(clears == 3 && retired == 1 && dhcp == 4);

    /* A replacement client or a configured address belongs to the new link. */
    owner = 11;
    link.index = 7;
    reconcile(&lease, &link, saved);
    link.index = 8;
    strcpy(current[IP_ADDRESS], "192.0.2.8");
    reconcile(&lease, &link, saved);
    assert(clears == 3 && retired == 1 && dhcp == 4 && owner == 11);
    return 0;
}
