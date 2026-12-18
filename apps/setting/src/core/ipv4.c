#include "core/ipv4.h"

#include <arpa/inet.h>
#include <stdbool.h>
#include <stddef.h>

static const char * parse_field(int field, const char * text, uint32_t * value)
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

const char * ipv4_set_field(ipv4_values_t values, int field, const char * text)
{
    if(field < 0 || field >= IP_FIELDS) return "IPv4 配置无效";
    uint32_t value;
    const char * error = parse_field(field, text, &value);
    if(error) return error;
    struct in_addr addr = {.s_addr = htonl(value)};
    return inet_ntop(AF_INET, &addr, values[field], sizeof(values[field])) ? NULL : "IPv4 地址无效";
}

static bool is_endpoint(uint32_t address, uint32_t mask)
{
    /* A /31 has two usable endpoints, not network/broadcast addresses. */
    uint32_t host = address & ~mask;
    return ~mask == 1 || (host && host != ~mask);
}

/* Validate the set on Save, so fields may be changed in any order.
 * DNS may be the gateway itself or a resolver outside the local subnet. */
const char * ipv4_validate_static(const ipv4_values_t values, int * invalid_field)
{
    uint32_t parsed[IP_FIELDS];
    for(int i = 0; i < IP_FIELDS; i++) {
        const char * error = parse_field(i, values[i], &parsed[i]);
        if(error) {
            *invalid_field = i;
            return error;
        }
    }
    uint32_t ip = parsed[IP_ADDRESS], gateway = parsed[IP_ROUTER], mask = parsed[IP_MASK], dns = parsed[IP_DNS];
    int field          = IP_ROUTER;
    const char * error = NULL;
    if(!is_endpoint(ip, mask)) {
        field = IP_ADDRESS;
        error = "不能使用网络地址或广播地址";
    } else if(ip == gateway) {
        error = "本机 IP 地址和网关不能相同";
    } else if((ip & mask) != (gateway & mask)) {
        error = "网关和本机 IP 地址不在同一网段";
    } else if(!is_endpoint(gateway, mask)) {
        error = "网关不能使用网络地址或广播地址";
    } else if((dns & mask) == (ip & mask) && !is_endpoint(dns, mask)) {
        field = IP_DNS;
        error = "DNS 不能使用网络地址或广播地址";
    }
    if(error) *invalid_field = field;
    return error;
}
