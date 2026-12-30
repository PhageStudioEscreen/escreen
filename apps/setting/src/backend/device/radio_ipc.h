#pragma once

#include "backend/device/bluez.h"

/* Local SOCK_SEQPACKET, one request per connection. No names, addresses,
 * credentials, process IDs or caller-supplied object paths on the wire. */
#define RADIO_DIR "/run/pgs-radio"
#define RADIO_SOCKET RADIO_DIR "/control"
#define RADIO_PROGRAM "/usr/sbin/pgs-radio"
typedef struct
{
    char action; /* ? snapshot, + enable, - forget policy, P pause, R resume */
    char key[65];
} radio_request_t;

typedef struct
{
    char key[65];
    uint8_t retry;
} radio_status_t;

bool radio_managed(void);
bool radio_command(char action, const bluez_peer_t * peer);
bool radio_read(bluez_report_t * report);
