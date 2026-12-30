#include "proxy_wire.h"
#include <arpa/inet.h>
#include <string.h>

static bool host_valid(const char * host)
{
    struct in_addr ipv4;
    if(inet_pton(AF_INET, host, &ipv4)) return true;
    /* Reject noncanonical numeric addresses (also hex, octal and short
     * forms understood by getaddrinfo), not just invalid dotted quads. */
    if(inet_aton(host, &ipv4) || !host[strspn(host, "0123456789.")]) return false;
    for(const char * p = host;; p++) {
        const char * label = p;
        while(g_ascii_isalnum(*p) || *p == '-') p++;
        if(p == label || p - label > 63 || *label == '-' || p[-1] == '-') return false;
        if(!*p) return true;
        if(*p != '.') return false;
    }
}

bool pgs_proxy_valid(const pgs_proxy_config_t * c)
{
    if(!c || (unsigned)c->type > PGS_PROXY_MIXED || !memchr(c->host, 0, sizeof(c->host))) return false;
    if(!c->enabled && !*c->host && !c->port) return true;
    return c->port && c->port <= 65535 && host_valid(c->host);
}

bool proxy_decode(pgs_proxy_config_t * out, gboolean enabled, guint type, const char * host, guint port)
{
    if(type > PGS_PROXY_MIXED || strlen(host) >= sizeof(out->host)) return false;
    *out = (pgs_proxy_config_t){.enabled = enabled, .type = type, .port = port};
    strcpy(out->host, host);
    return pgs_proxy_valid(out);
}

bool proxy_unpack(GVariant * reply, pgs_proxy_snapshot_t * out)
{
    const char *epoch, *host;
    guint type, port;
    gboolean enabled, writable;
    g_variant_get(reply, "(&subu&sub)", &epoch, &out->revision, &enabled, &type, &host, &port, &writable);
    if(!*epoch || strlen(epoch) >= sizeof(out->epoch) || !proxy_decode(&out->config, enabled, type, host, port))
        return false;
    strcpy(out->epoch, epoch);
    out->writable = writable;
    return true;
}
