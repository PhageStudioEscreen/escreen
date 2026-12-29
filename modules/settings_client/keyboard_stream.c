#include "keyboard_stream.h"
#include "wire.h"
#include <errno.h>
#include <glib-unix.h>
#include <sys/socket.h>
#include <unistd.h>

void keyboard_stream_stop(keyboard_stream_t * s)
{
    if(!s->source) return;
    g_source_destroy(s->source);
    g_source_unref(s->source);
    s->source = NULL;
    close(s->fd);
    s->active = 0;
    g_mutex_lock(&s->lock);
    s->pending = (pgs_keyboard_events_t){.reset = true};
    g_mutex_unlock(&s->lock);
}

static gboolean consume(gint fd, GIOCondition condition, gpointer data)
{
    keyboard_stream_t * s = data;
    if(condition & (G_IO_ERR | G_IO_HUP | G_IO_NVAL)) goto lost;
    for(unsigned i = 0; i < 64; ++i) {
        keyboard_packet_t packet;
        ssize_t n = recv(fd, &packet, sizeof(packet), MSG_DONTWAIT | MSG_TRUNC);
        if(n < 0 && errno == EINTR) continue;
        if(n < 0 && errno == EAGAIN) break;
        if(n < PGS_STREAM_PREFIX || n > (ssize_t)sizeof(packet) || packet.version != PGS_STREAM_VERSION ||
           packet.has_wpm > 1 || (packet.has_wpm && !(s->active & PGS_KBD_WPM)) ||
           (n > PGS_STREAM_PREFIX && !(s->active & PGS_KBD_KEYS)))
            goto lost;
        g_mutex_lock(&s->lock);
        pgs_keyboard_events_t * p = &s->pending;
        if(packet.has_wpm) {
            p->has_wpm = true;
            p->wpm     = packet.wpm;
        }
        unsigned count = MIN((size_t)(n - PGS_STREAM_PREFIX), sizeof(p->keys) - p->count);
        memcpy(p->keys + p->count, packet.keys, count);
        p->count += count;
        g_mutex_unlock(&s->lock);
    }
    return G_SOURCE_CONTINUE;
lost:
    keyboard_stream_stop(s);
    return G_SOURCE_REMOVE;
}

void keyboard_stream_sync(keyboard_stream_t * s, GDBusConnection * bus, const char * owner, GCancellable * cancel,
                          const char * epoch, const pgs_keyboard_t * k)
{
    if(!s->wanted) return;
    unsigned mask = k->has_indicators ? k->indicators.streams & s->wanted : 0;
    if(s->generation != k->generation || strcmp(s->epoch, epoch)) {
        keyboard_stream_stop(s);
        g_mutex_lock(&s->lock);
        g_strlcpy(s->epoch, epoch, sizeof(s->epoch));
        s->generation = k->generation;
        g_mutex_unlock(&s->lock);
        s->retry = 0;
    }
    if(!bus || !owner || !mask || !k->valid || strcmp(k->link, "Ready")) {
        keyboard_stream_stop(s);
        return;
    }
    if(s->active == mask) return;
    keyboard_stream_stop(s);
    gint64 now = g_get_monotonic_time();
    if(now < s->retry) return;
    s->retry                   = now + G_USEC_PER_SEC;
    g_autoptr(GUnixFDList) fds = NULL;
    g_autoptr(GVariant) result = g_dbus_connection_call_with_unix_fd_list_sync(
        bus, owner, SETTINGS_OBJECT, SETTINGS_BUS, "OpenKeyboardStream",
        g_variant_new("(stu)", epoch, k->generation, mask), G_VARIANT_TYPE("(h)"), G_DBUS_CALL_FLAGS_NO_AUTO_START,
        1000, NULL, &fds, cancel, NULL);
    if(!result || !fds || g_unix_fd_list_get_length(fds) != 1) return;
    int index;
    g_variant_get(result, "(h)", &index);
    if(index != 0) return;
    int fd = g_unix_fd_list_get(fds, index, NULL);
    if(fd < 0) return;
    int type;
    socklen_t len = sizeof(type);
    if(getsockopt(fd, SOL_SOCKET, SO_TYPE, &type, &len) || type != SOCK_SEQPACKET) {
        close(fd);
        return;
    }
    s->fd     = fd;
    s->active = mask;
    s->source = g_unix_fd_source_new(fd, G_IO_IN | G_IO_ERR | G_IO_HUP | G_IO_NVAL);
    g_source_set_callback(s->source, G_SOURCE_FUNC(consume), s, NULL);
    g_source_attach(s->source, g_main_context_get_thread_default());
}
