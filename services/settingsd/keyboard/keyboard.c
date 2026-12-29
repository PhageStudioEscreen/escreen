#define _GNU_SOURCE
#include "keyboard.h"
#include "sample.h"
#include "reports.h"
#include "pgs_wake.h"
#include "wire.h"
#include "activity.h"
#include "backend/common/uart_hid.h"

#include <errno.h>
#include <poll.h>
#include <sys/eventfd.h>
#include <sys/inotify.h>
#include <time.h>
#include <unistd.h>

#define SECOND ((int64_t)G_USEC_PER_SEC)
#define TTL (75 * SECOND)
#define SET(field, text) g_strlcpy(field, text, sizeof(field))
#define HINT(scope) (1u << (scope))

/* The order is the priority. Only this table can originate a HID write. */
enum { VERSION, BATTERY, FIRST_THEME, WPM = FIRST_THEME + 4, COMMANDS };
static const uint8_t commands[COMMANDS] = {
    id_scr_get_protocol_version, id_scr_get_bat, id_scr_get_macro, id_scr_get_layer, id_scr_get_led,
    id_scr_get_output,           id_scr_get_wpm};

typedef struct
{
    bool pending;
    unsigned failures;
    int64_t retry;
} command_t;

typedef struct
{
    keyboard_info_t device;
    pgs_keyboard_t state;
    int fd, flight;
    int64_t deadline, next_scan, next_hint_scan, next_open, sample_time, next_theme;
    bool internal, observed, theme, indicators, battery, bound, awaiting_write, version_written;
    bool private_wpm;
    int64_t write_retry;
    command_t command[COMMANDS];
} session_t;

void keyboard_wake(keyboard_t * k)
{
    if(k->wake < 0) return;
    while(eventfd_write(k->wake, 1) < 0 && errno == EINTR) {
    }
}

static void clear_sample(pgs_keyboard_t * state, const char * sample, const char * reason)
{
    SET(state->sample, sample);
    SET(state->reason, reason);
    state->has_level = false;
    state->level     = 0;
    state->charge    = PGS_CHARGE_UNKNOWN;
}

static void expire(pgs_keyboard_t * state, int64_t now, int64_t sampled)
{
    if(!strcmp(state->sample, "Fresh") && (now < sampled || now - sampled >= TTL))
        clear_sample(state, "Stale", "Expired");
}

pgs_keyboard_t keyboard_snapshot(keyboard_t * k)
{
    /* The caller can expire a sample even if the transport is stuck. */
    int64_t now = display_time();
    g_mutex_lock(&k->lock);
    pgs_keyboard_t state = k->published;
    expire(&state, MAX(now, k->sampled_at), k->sampled_at);
    if(!pgs_keyboard_equal(&state, &k->published)) {
        state.sequence++;
        k->published = state;
    }
    g_mutex_unlock(&k->lock);
    return state;
}

const char * keyboard_request(keyboard_t * k, uint64_t generation, const char * name)
{
    unsigned scope = 0;
    while(scope < PGS_KBD_SCOPES && strcmp(name, keyboard_scope_name(scope))) scope++;
    if(scope == PGS_KBD_SCOPES) return "InvalidArgs";
    g_mutex_lock(&k->lock);
    bool current = generation == k->published.generation;
    if(current && k->thread && k->enabled && (!k->internal || scope != PGS_KBD_BATTERY)) {
        k->requested |= HINT(scope);
        keyboard_wake(k);
    }
    g_mutex_unlock(&k->lock);
    return current ? NULL : "Conflict";
}

#ifdef SETTINGS_TEST
#include <sys/socket.h>
#include <sys/un.h>
/* Private, packet-preserving test endpoint under the service fixture. */
static int connect_device(const keyboard_info_t * device)
{
    struct sockaddr_un address = {.sun_family = AF_UNIX};
    g_snprintf(address.sun_path, sizeof(address.sun_path), "run/%s", device->hidraw);
    int fd = socket(AF_UNIX, SOCK_SEQPACKET | SOCK_CLOEXEC | SOCK_NONBLOCK, 0);
    if(fd >= 0 && connect(fd, (struct sockaddr *)&address, sizeof(address))) {
        close(fd);
        return -1;
    }
    return fd;
}
#else
static int connect_device(const keyboard_info_t * device)
{
    return uart_hid_open(device, true);
}
#endif

static void disconnect_device(session_t * s)
{
    if(s->fd >= 0) close(s->fd);
    *s = (session_t){.fd       = -1,
                     .flight   = -1,
                     .internal = s->internal,
                     .state    = {.generation = s->state.generation + 1,
                                  .valid      = true,
                                  .link       = "Waiting",
                                  .sample     = "Empty",
                                  .reason     = "NotEnumerated"}};
}

static void link_state(session_t * s, const char * link, const char * reason)
{
    SET(s->state.link, link);
    clear_sample(&s->state, "Empty", reason);
}

static void discover(session_t * s, int64_t now)
{
    keyboard_info_t info;
    uart_hid_read(&info, "sys");
    if(!s->bound || !uart_hid_same(&s->device, &info)) {
        if(s->bound) disconnect_device(s);
        s->device = info;
        s->bound  = true;
    }
    s->next_scan      = now + SECOND;
    s->next_hint_scan = now + SECOND / 5;
    if(s->fd >= 0) return;
    if(info.state == KBD_AMBIGUOUS) return link_state(s, "Ambiguous", "MultipleDevices");
    if(info.state == KBD_NO_INTERFACE) return link_state(s, "Absent", "NoInterface");
    if(info.state == KBD_UNAVAILABLE) return link_state(s, "Unavailable", "EnumerationFailed");
    if(info.state != KBD_ENUMERATED) return link_state(s, "Waiting", "NotEnumerated");
    SET(s->state.port, info.port);
    SET(s->state.instance, info.instance);
    if(!*info.hidraw) return link_state(s, "Waiting", "NoHidraw");
    if(!info.reports.query_v1 || info.reports.bytes[KBD_RX] < ESCREEN_STATE_SIZE || info.reports.bytes[KBD_TX] < 2)
        return link_state(s, "Unsupported", "NoCollection");
    if(now < s->next_open) return;
    s->fd = connect_device(&info);
    if(s->fd < 0) {
        s->next_open = now + SECOND;
        return link_state(s, "Unavailable", errno == EACCES || errno == EPERM ? "AccessDenied" : "OpenFailed");
    }
    link_state(s, "Probing", "");
    s->command[VERSION].pending = true;
}

/* Query replies and unsolicited changes are indistinguishable. Never use a
 * matching opcode as proof of a particular transaction or retain the tail. */
static void receive(session_t * s, const uint8_t * data, int64_t now)
{
    int cmd = 0;
    while(cmd < COMMANDS && data[1] != commands[cmd]) cmd++;
    if(cmd == COMMANDS) return;
    if(cmd == VERSION) {
        unsigned version = data[2] | ((unsigned)data[3] << 8);
        if(s->state.has_protocol && s->state.protocol != version) {
            disconnect_device(s);
            return;
        }
        if(!s->state.has_protocol) {
            /* A late version is useful only after at least one complete
             * probe. Short writes and EAGAIN also have a retry counter. */
            if(!s->version_written) return;
            s->state.has_protocol = true;
            s->state.protocol     = version;
            if(version == 1) {
                link_state(s, "Ready", "");
                s->state.has_indicators     = true;
                s->state.indicators.streams = PGS_KBD_WPM | (s->device.reports.monitor_input ? PGS_KBD_KEYS : 0);
                s->battery                  = !s->internal;
            } else
                link_state(s, "Unsupported", "ProtocolVersion");
        }
    } else if(!s->state.has_protocol || s->state.protocol != 1)
        return;
    if(cmd == BATTERY) {
        if(!keyboard_sample(&s->state, &s->observed, data[2], data[3])) {
            clear_sample(&s->state, "Empty", "InvalidSample");
            /* Do not sustain a hot loop on a placeholder. */
            if(s->flight == BATTERY && !s->awaiting_write) s->deadline = now;
            return;
        }
        SET(s->state.sample, "Fresh");
        SET(s->state.reason, (!s->state.has_level || data[2] > 2) ? "PartialSample" : "");
        s->sample_time = now;
        s->battery     = false;
    }
    /* A theme reader may have opened after a spontaneous push. Its
     * initial request must still be sent to populate that private queue. */
    bool queued = cmd >= FIRST_THEME && s->flight != cmd && s->command[cmd].pending;
    if(s->flight == cmd && !s->awaiting_write) s->flight = -1;
    s->command[cmd] = (command_t){.pending = queued};
}

static void timeout(session_t * s, int cmd, int64_t now, const char * reason)
{
    static const int backoff[] = {1, 4, 15, 30};
    command_t * c              = &s->command[cmd];
    c->retry                   = now + backoff[c->failures] * SECOND;
    if(c->failures + 1 < G_N_ELEMENTS(backoff)) c->failures++;
    c->pending        = true;
    s->awaiting_write = false;
    s->flight         = -1;
    if(cmd < FIRST_THEME && strcmp(s->state.sample, "Stale") && strcmp(s->state.reason, "InvalidSample"))
        SET(s->state.reason, reason);
}

/* Bound each pass so a continuously readable device cannot starve
 * cancellation, deadlines or the next permitted query. */
static bool read_batch(session_t * s, int64_t now, unsigned streams, pgs_keyboard_events_t * events)
{
    for(unsigned n = 0; n < 64 && s->fd >= 0; n++) {
        uint8_t data[ESCREEN_READ_SIZE];
        ssize_t bytes = read(s->fd, data, sizeof(data));
        if(bytes < 0 && errno == EINTR) continue;
        if(bytes < 0 && errno == EAGAIN) return true;
        if(bytes <= 0) {
            disconnect_device(s);
            return false;
        }
        if(escreen_status(data, (size_t)bytes)) receive(s, data, now);
        if(s->state.has_indicators) keyboard_decode(&s->state.indicators, events, streams, data, (size_t)bytes);
    }
    return false;
}

static void schedule(session_t * s, int64_t now)
{
    if(!s->state.has_protocol || s->state.protocol != 1) return;
    if((s->theme || s->indicators) && now >= s->next_theme) {
        /* Preserve the five-query legacy theme group. New subscriptions
         * request WPM only on a private stream, never as public state. */
        static const uint8_t groups[] = {PGS_KBD_MACRO, PGS_KBD_LAYER, PGS_KBD_LOCKS, PGS_KBD_OUTPUT};
        for(int i = FIRST_THEME; i < WPM; i++) {
            if(s->theme || (s->flight != i && !(s->state.indicators.known & groups[i - FIRST_THEME])))
                s->command[i].pending = true;
        }
        if(s->theme) {
            s->private_wpm          = false;
            s->command[WPM].pending = true;
        }
        s->next_theme = now + SECOND;
        s->battery |= s->theme;
        s->theme = s->indicators = false;
    }
    if(s->flight != BATTERY &&
       ((s->battery && (strcmp(s->state.sample, "Fresh") || now - s->sample_time >= 5 * SECOND)) ||
        (!s->internal && now - s->sample_time >= 30 * SECOND)))
        s->command[BATTERY].pending = true;
    s->battery = false;
}

static void send_next(session_t * s, int64_t now)
{
    if((s->flight >= 0 && (!s->awaiting_write || now < s->write_retry)) ||
       (s->state.has_protocol && s->state.protocol != 1))
        return;
    if(!s->awaiting_write) {
        int cmd = 0;
        while(cmd < COMMANDS && (!s->command[cmd].pending || now < s->command[cmd].retry)) cmd++;
        if(cmd == COMMANDS || (cmd != VERSION && !s->state.has_protocol)) return;
        s->command[cmd].pending = false;
        s->flight               = cmd;
        s->deadline             = now + 350000;
    }
    int cmd               = s->flight;
    const uint8_t query[] = {ESCREEN_OUT, commands[cmd]};
    ssize_t n;
    do {
#ifdef SETTINGS_TEST
        /* Deterministic one-shot transport faults, in the private fixture only. */
        if(!unlink("keyboard-eintr")) {
            errno = EINTR;
            n     = -1;
        } else if(!unlink("keyboard-again")) {
            errno = EAGAIN;
            n     = -1;
        } else if(!unlink("keyboard-short"))
            n = 1;
        else
            n = send(s->fd, query, sizeof(query), MSG_NOSIGNAL);
#else
        n = write(s->fd, query, sizeof(query));
#endif
    } while(n < 0 && errno == EINTR && display_time() < s->deadline);
    s->awaiting_write = n < 0 && errno == EAGAIN;
    if(s->awaiting_write)
        s->write_retry = now + 10000;
    else if(n < 0 && (errno == ENODEV || errno == EPIPE || errno == EIO))
        disconnect_device(s);
    else if(n != sizeof(query))
        timeout(s, cmd, now, "WriteError");
    else if(cmd == VERSION)
        s->version_written = true;
}

static int wait_ms(const session_t * s, int64_t now, bool off)
{
#ifdef SETTINGS_TEST
    (void)s;
    (void)now;
    (void)off;
    return 20;
#else
    int64_t next = MIN(s->next_scan, now + SECOND);
    if(s->flight >= 0) next = MIN(next, s->deadline);
    if(!off && s->awaiting_write) next = MIN(next, s->write_retry);
    if(!strcmp(s->state.sample, "Fresh")) next = MIN(next, s->sample_time + TTL);
    if(!off && s->fd >= 0 && s->flight < 0) {
        if((s->theme || s->indicators) && s->state.protocol == 1) next = MIN(next, s->next_theme);
        if(!s->internal && s->state.protocol == 1 && !s->command[BATTERY].pending)
            next = MIN(next, s->sample_time + 30 * SECOND);
        for(int i = 0; i < COMMANDS; i++)
            if(s->command[i].pending) next = MIN(next, s->command[i].retry);
    }
    return MAX(1, (next - now + 999) / 1000);
#endif
}

static bool changed(int watch)
{
    if(watch < 0) return false;
    char events[4096];
    ssize_t n = read(watch, events, sizeof(events));
    for(ssize_t off = 0; off + (ssize_t)sizeof(struct inotify_event) <= n;) {
        struct inotify_event ev;
        memcpy(&ev, events + off, sizeof(ev));
        if((ev.mask & IN_Q_OVERFLOW) || (ev.len && !strncmp(events + off + sizeof(ev), "hidraw", 6))) return true;
        off += sizeof(ev) + ev.len;
    }
    return false;
}

static gpointer worker(gpointer data)
{
    keyboard_t * k = data;
    session_t s    = {.fd = -1, .flight = -1};
    uint64_t reset = 0, armed = 0;
    int watch = -1;
#ifndef SETTINGS_TEST
    watch = inotify_init1(IN_CLOEXEC | IN_NONBLOCK);
    if(watch >= 0 && inotify_add_watch(watch, "/dev", IN_CREATE | IN_DELETE | IN_MOVED_FROM | IN_MOVED_TO) < 0) {
        close(watch);
        watch = -1;
    }
#endif
    int64_t suspend_offset = INT64_MIN;
    for(;;) {
        g_mutex_lock(&k->lock);
        bool stop = k->stop, enabled = k->enabled, off = g_atomic_int_get(&k->off);
        uint64_t serial = k->reset, hinted_generation = k->published.generation;
        bool internal    = k->internal;
        uint64_t channel = k->stream_serial;
        unsigned streams = k->streams;
        unsigned hints   = k->requested;
        k->requested     = 0;
        g_mutex_unlock(&k->lock);
        if(stop) break;
        if(reset != serial) {
            disconnect_device(&s);
            s.state.generation = 1;
            reset              = serial;
            s.internal         = internal;
        }
        int64_t now = display_time();
        struct timespec boot;
        if(clock_gettime(CLOCK_BOOTTIME, &boot) == 0) {
            int64_t delta = (int64_t)boot.tv_sec * SECOND + boot.tv_nsec / 1000 - g_get_monotonic_time();
            if(suspend_offset != INT64_MIN && delta > suspend_offset + 100000) disconnect_device(&s);
            suspend_offset = delta;
        }
        if(enabled) {
            bool rescan = changed(watch);
            if(now >= s.next_scan || rescan || (hints && now >= s.next_hint_scan)) discover(&s, now);
            /* A HUP or resume can invalidate the published generation even
             * before discover() runs, not just during enumeration. */
            if(s.state.generation != hinted_generation) hints = 0;
            if(hints & HINT(PGS_KBD_THEME)) s.theme = true;
            if(hints & HINT(PGS_KBD_INDICATORS)) s.indicators = true;
            if(hints & HINT(PGS_KBD_BATTERY)) s.battery = true;
            pgs_keyboard_t last_checked = s.state;
            /* Never give a new subscriber the pre-existing HID backlog.
             * Drain in bounded passes before arming its private channel. */
            pgs_keyboard_events_t events = {0};
            bool drained                 = read_batch(&s, now, !off && armed == channel ? streams : 0, &events);
            if(drained && streams && armed != channel && s.state.generation == hinted_generation) {
                armed = channel;
                if((streams & PGS_KBD_WPM) && !s.command[WPM].pending && s.flight != WPM) {
                    s.private_wpm          = true;
                    s.command[WPM].pending = true;
                }
            }
            now = display_time();
            if(s.flight >= 0 && now >= s.deadline) timeout(&s, s.flight, now, "Timeout");
            /* Do not continue retrying a private initial WPM query after
             * the subscriber left. Already written requests may finish. */
            if(s.private_wpm && !(streams & PGS_KBD_WPM)) {
                s.command[WPM].pending = false;
                if(s.flight == WPM && s.awaiting_write) {
                    s.flight         = -1;
                    s.awaiting_write = false;
                }
            }
            expire(&s.state, now, s.sample_time);
            g_mutex_lock(&k->lock);
            bool allowed = k->reset == reset && !k->stop && !g_atomic_int_get(&k->off);
            g_mutex_unlock(&k->lock);
            if(allowed && s.fd >= 0) {
                schedule(&s, now);
                send_next(&s, now);
            }
            /* Never publish reports from an instance replaced mid-read. */
            if(s.fd >= 0 && (changed(watch) || !pgs_keyboard_equal(&s.state, &last_checked)))
                discover(&s, display_time());
            expire(&s.state, display_time(), s.sample_time);
            g_mutex_lock(&k->lock);
            if(k->reset == reset) {
                if(!pgs_keyboard_equal(&s.state, &k->published)) {
                    if(k->published.generation != s.state.generation) {
                        k->requested = 0;
                        keyboard_stream_close(k);
                    }
                    s.state.sequence = k->published.sequence + 1;
                    k->published     = s.state;
                }
                k->sampled_at = s.sample_time;
                keyboard_stream_send(k, channel, &events);
            }
            g_mutex_unlock(&k->lock);
        }
        struct pollfd fds[] = {{k->wake, POLLIN, 0}, {enabled ? watch : -1, POLLIN, 0}, {s.fd, POLLIN, 0}};
        int rc              = poll(fds, 3, enabled ? wait_ms(&s, display_time(), off) : -1);
        if(rc > 0 && fds[0].revents & POLLIN) {
            eventfd_t v;
            (void)eventfd_read(k->wake, &v);
        }
        if(rc > 0 && fds[2].revents & (POLLHUP | POLLERR | POLLNVAL)) disconnect_device(&s);
    }
    if(watch >= 0) close(watch);
    disconnect_device(&s);
    return NULL;
}

void keyboard_init(keyboard_t * k)
{
    g_mutex_init(&k->lock);
    /* Open once before display_start and close only after display_stop:
     * closing a descriptor mid-session would release POSIX wake locks. */
    k->gate   = pgs_wake_open();
    k->stream = -1;
    k->wake   = eventfd(0, EFD_CLOEXEC | EFD_NONBLOCK);
}

void keyboard_reset(keyboard_t * k, bool enabled, bool internal)
{
    g_mutex_lock(&k->lock);
    k->enabled  = enabled && k->wake >= 0;
    k->internal = internal;
    k->reset++;
    keyboard_stream_close(k);
    k->requested  = 0;
    k->sampled_at = 0;
    k->published  = (pgs_keyboard_t){.valid = true, .sequence = 1, .generation = 1, .sample = "Empty"};
    SET(k->published.link, !enabled ? "Disabled" : k->wake < 0 ? "Unavailable" : "Waiting");
    SET(k->published.reason, !enabled ? "PolicyDisabled" : k->wake < 0 ? "MonitorUnavailable" : "NotEnumerated");
    if(k->enabled && !k->thread) k->thread = g_thread_new("keyboard", worker, k);
    keyboard_wake(k);
    g_mutex_unlock(&k->lock);
}

void keyboard_close(keyboard_t * k)
{
    g_mutex_lock(&k->lock);
    k->stop = true;
    keyboard_wake(k);
    g_mutex_unlock(&k->lock);
    if(k->thread) g_thread_join(k->thread);
    keyboard_stream_close(k);
    if(k->gate >= 0) close(k->gate);
    if(k->wake >= 0) close(k->wake);
    g_mutex_clear(&k->lock);
}
