#pragma once

#include <string.h>

/* Badges never authorize a package or change the user's source configuration.
 * Entry zero is derived from the firmware's existing release key. */
typedef struct
{
    const char *fingerprint, *spki, *badge;
} developer_t;

extern const developer_t developer_registry[];

static inline const developer_t * developer_lookup(const char * fingerprint)
{
    for(const developer_t * p = developer_registry; p->fingerprint; p++)
        if(!strcmp(p->fingerprint, fingerprint)) return p;
    return NULL;
}

/* Only canonical Ed25519 PEM is recognized when listing configured sources.
 * Installation always uses the package manager's verified DER fingerprint. */
static inline const developer_t * developer_source(const char * pem)
{
    static const char begin[] = "-----BEGIN PUBLIC KEY-----", end[] = "-----END PUBLIC KEY-----";
    if(strncmp(pem, begin, sizeof(begin) - 1)) return NULL;
    pem += sizeof(begin) - 1;
    if(*pem == '\r') pem++;
    if(*pem++ != '\n') return NULL;
    size_t n = strcspn(pem, "\r\n");
    if(n != 60) return NULL;
    const char * tail = pem + n;
    if(*tail == '\r') tail++;
    if(*tail++ != '\n' || strncmp(tail, end, sizeof(end) - 1)) return NULL;
    tail += sizeof(end) - 1;
    if(*tail && strcmp(tail, "\n") && strcmp(tail, "\r\n")) return NULL;
    for(const developer_t * p = developer_registry; p->fingerprint; p++)
        if(!memcmp(pem, p->spki, n)) return p;
    return NULL;
}

static inline const char * developer_badge(const developer_t * developer)
{
    return developer ? developer->badge : "第三方开发者 · 未认证";
}
