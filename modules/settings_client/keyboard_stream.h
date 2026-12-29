#pragma once
#include "pgs_keyboard.h"
#include <gio/gio.h>
#ifndef G_TYPE_UNIX_FD_LIST
/* Older host installations ship this separately from gio.h. */
#include <gio-unix-2.0/gio/gunixfdlist.h>
#endif

/* Local SOCK_SEQPACKET, one direction only. Transmit the prefix and
 * exactly the populated keys. No coordinates, timestamps or HID padding. */
enum { PGS_STREAM_VERSION = 1, PGS_STREAM_PREFIX = 3 };
typedef struct
{
    uint8_t version, has_wpm, wpm;
    uint8_t keys[PGS_KBD_KEY_LIMIT];
} keyboard_packet_t;

typedef struct
{
    /* Only the settings worker touches the descriptor and its GSource. */
    unsigned wanted, active;
    int fd;
    GSource * source;
    gint64 retry;
    GMutex lock;
    char epoch[64];
    uint64_t generation;
    pgs_keyboard_events_t pending;
} keyboard_stream_t;

void keyboard_stream_stop(keyboard_stream_t * s);
void keyboard_stream_sync(keyboard_stream_t * s, GDBusConnection * bus, const char * owner, GCancellable * cancel,
                          const char * epoch, const pgs_keyboard_t * k);
