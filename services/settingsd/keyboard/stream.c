#define _GNU_SOURCE
#include "keyboard.h"
#include "keyboard_stream.h"
#include "pgs_wake.h"
#include <poll.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <unistd.h>

/* The caller's PID comes from the bus, not a caller-supplied app name.
 * Root is the current firmware trust boundary, not a sandbox between apps. */
static bool foreground(const keyboard_t * k, pid_t pid)
{
    if(pid <= 0 || g_atomic_int_get(&k->off) || pgs_wake_owner(k->gate) != pid) return false;
#ifndef SETTINGS_TEST
    char exe[64];
    struct stat expected, actual;
    g_snprintf(exe, sizeof(exe), "/proc/%d/exe", pid);
    if(stat("/usr/lib/pgs/apps/keyboard/pgs_keyboard", &expected) || stat(exe, &actual) ||
       expected.st_dev != actual.st_dev || expected.st_ino != actual.st_ino)
        return false;
#endif
    return true;
}

/* All stream fields are protected by the keyboard mutex. No socket or
 * D-Bus wait is allowed on the HID worker. */
void keyboard_stream_close(keyboard_t * k)
{
    if(k->stream >= 0) close(k->stream);
    k->stream  = -1;
    k->streams = 0;
    k->pid     = 0;
    k->stream_serial++;
}

const char * keyboard_stream_open(keyboard_t * k, pid_t pid, uint64_t generation, unsigned streams, int * channel)
{
    if(!streams || (streams & ~PGS_KBD_LIVE_MASK)) return "InvalidArgs";
    if(!foreground(k, pid)) return "AccessDenied";
    int pair[2];
    if(socketpair(AF_UNIX, SOCK_SEQPACKET | SOCK_NONBLOCK | SOCK_CLOEXEC, 0, pair)) return "NotReady";
    const char * error = NULL;
    g_mutex_lock(&k->lock);
    if(k->published.generation != generation)
        error = "Conflict";
    else if(!k->enabled || k->stop || !k->published.has_indicators || (streams & ~k->published.indicators.streams) ||
            shutdown(pair[1], SHUT_WR))
        error = "NotReady";
    else {
        keyboard_stream_close(k);
        k->stream  = pair[0];
        k->pid     = pid;
        k->streams = streams;
        *channel   = pair[1];
    }
    g_mutex_unlock(&k->lock);
    if(error) {
        close(pair[0]);
        close(pair[1]);
    } else
        keyboard_wake(k);
    return error;
}

void keyboard_stream_send(keyboard_t * k, uint64_t serial, const pgs_keyboard_events_t * events)
{
    if(k->stream < 0 || k->stream_serial != serial) return;
    struct pollfd p = {.fd = k->stream};
    if(!foreground(k, k->pid) || poll(&p, 1, 0) != 0) {
        keyboard_stream_close(k);
        return;
    }
    unsigned count = (k->streams & PGS_KBD_KEYS) ? events->count : 0;
    bool wpm       = (k->streams & PGS_KBD_WPM) && events->has_wpm;
    if((!count && !wpm) || count > PGS_KBD_KEY_LIMIT) return;
    keyboard_packet_t packet = {.version = PGS_STREAM_VERSION, .has_wpm = wpm, .wpm = wpm ? events->wpm : 0};
    memcpy(packet.keys, events->keys, count);
    size_t len = PGS_STREAM_PREFIX + count;
    /* A stalled peer must not delay device queries or replay a backlog.
     * End this subscription; the client discards the old queue on HUP. */
    if(send(k->stream, &packet, len, MSG_NOSIGNAL | MSG_DONTWAIT) != (ssize_t)len) keyboard_stream_close(k);
}
