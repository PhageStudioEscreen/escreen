#include "menus/wlan/controller.h"

#include "address/option.h"
#include "router/option.h"
#include "mask/option.h"
#include "dns/option.h"

#include <arpa/inet.h>
#include <stdio.h>

const wifi_ip_field_t * const wifi_ip_fields[IP_FIELDS] = {
    [IP_ADDRESS] = &address_field,
    [IP_ROUTER]  = &router_field,
    [IP_MASK]    = &mask_field,
    [IP_DNS]     = &dns_field,
};

const char * settings_wifi_ip(const settings_network_t * net, const wifi_ip_config_t * config, int field)
{
    return config->manual ? config->value[field] : wifi_ip_fields[field]->dhcp(net);
}

static const char * parse_ip_field(int field, const char * text, uint32_t * value)
{
    struct in_addr addr;
    if(!text || inet_pton(AF_INET, text, &addr) != 1) return field == IP_MASK ? "子网掩码无效" : "IPv4 地址无效";
    *value = ntohl(addr.s_addr);
    if(field == IP_MASK) {
        uint32_t host = ~*value;
        if(!*value || !host || (host & (host + 1))) return "子网掩码无效";
    } else {
        unsigned first = *value >> 24;
        if(!first || first >= 224 || (first == 127 && field != IP_DNS)) return "请使用有效的单播地址";
    }
    return NULL;
}

bool settings_wifi_submit_ip(settings_wifi_t * w, const char * text)
{
    wifi_ip_editor_t * e = &w->editor;
    uint32_t value;
    if(!e->editing) return false;
    e->error = parse_ip_field(e->focus, text, &value);
    if(e->error) return false;
    snprintf(e->draft.value[e->focus], sizeof(e->draft.value[0]), "%s", text);
    e->editing = false;
    return true;
}

/* Check relationships only on Save: changing subnets requires editing
 * the address, mask and gateway independently, in any order. */
static bool wifi_ip_valid(wifi_ip_editor_t * e)
{
    uint32_t values[IP_FIELDS];
    for(int i = 0; i < IP_FIELDS; i++) {
        e->error = parse_ip_field(i, e->draft.value[i], &values[i]);
        if(e->error) {
            e->focus = i;
            return false;
        }
    }
    uint32_t ip = values[IP_ADDRESS], router = values[IP_ROUTER], mask = values[IP_MASK];
    if(ip == router) {
        e->focus = IP_ROUTER;
        e->error = "IP 地址和路由器地址不能相同";
    } else if((ip & mask) != (router & mask)) {
        e->focus = IP_ROUTER;
        e->error = "路由器和 IP 地址不在同一网段";
    } else if(~mask > 1) {
        /* A /31 has two usable endpoints, not network/broadcast addresses. */
        for(int i = IP_ADDRESS; i <= IP_ROUTER; i++) {
            uint32_t host = values[i] & ~mask;
            if(!host || host == ~mask) {
                e->focus = i;
                e->error = "不能使用网络地址或广播地址";
                break;
            }
        }
    }
    return !e->error;
}

void wifi_ip_input(settings_wifi_t * w, settings_key_t key)
{
    wifi_ip_editor_t * e = &w->editor;
    if(key == NAV_SCAN) return;
    e->error = NULL;
    if(key == NAV_BACK) {
        if(e->editing)
            e->editing = false;
        else
            *e = (wifi_ip_editor_t){0};
        return;
    }
    if(e->editing) return;
    if(key == NAV_ENTER) {
        if(e->focus == IP_SAVE) {
            if(e->draft.manual && !wifi_ip_valid(e)) return;
            w->backend->save_ip(&w->state, w->state.connected, &e->draft);
            *e = (wifi_ip_editor_t){0};
        } else if(e->focus == IP_MODE) {
            e->draft.manual = !e->draft.manual;
        } else {
            e->editing = true;
        }
    } else if(key == NAV_LEFT || key == NAV_RIGHT) {
        if(e->focus == IP_MODE)
            e->draft.manual = key == NAV_RIGHT;
        else if(e->focus < IP_FIELDS)
            e->focus ^= 1;
    } else {
        bool down = key == NAV_DOWN;
        if(e->focus == IP_MODE)
            e->focus = down && e->draft.manual ? IP_ADDRESS : IP_SAVE;
        else if(e->focus == IP_SAVE)
            e->focus = !down && e->draft.manual ? IP_MASK : IP_MODE;
        else if(e->focus < IP_MASK)
            e->focus = down ? e->focus + 2 : IP_MODE;
        else
            e->focus = down ? IP_SAVE : e->focus - 2;
    }
}

void wifi_ip_open(settings_wifi_t * w, int id)
{
    w->editor                = (wifi_ip_editor_t){.open = true, .focus = IP_MODE, .draft = w->state.ip[id]};
    wifi_ip_config_t * draft = &w->editor.draft;
    if(!draft->value[IP_ADDRESS][0]) {
        for(int i = 0; i < IP_FIELDS; i++) {
            const char * value = settings_wifi_ip(&w->state.networks[id], &w->state.ip[id], i);
            snprintf(draft->value[i], sizeof(draft->value[i]), "%s", value);
        }
    }
}
