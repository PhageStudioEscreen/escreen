#include "keyboard_hidraw.h"

#if defined(PC_SIM) && PC_SIM
bool keyboard_feed_start(keyboard_needs_t needs)
{
    (void)needs;
    return true;
}
void keyboard_feed_stop(void)
{}
void keyboard_feed_take(keyboard_frame_t * frame)
{
    *frame = (keyboard_frame_t){0};
}
#else
#include "backend/common/uart_hid.h"
#include "pgs_settings.h"
#include <errno.h>
#include <glib.h>
#include <poll.h>
#include <sys/eventfd.h>
#include <unistd.h>

static GMutex lock;
static GThread * thread;
static int quit_fd = -1;
static keyboard_batch_t pending;

typedef struct
{
    keyboard_needs_t needs;
    keyboard_info_t device;
    int fd;
    gint64 scan;
    bool online, requested, state_input;
    uint8_t charge, level;
} reader_t;

void keyboard_feed_take(keyboard_frame_t * frame)
{
    g_mutex_lock(&lock);
    keyboard_batch_t batch = pending;
    pending                = (keyboard_batch_t){0};
    g_mutex_unlock(&lock);
    keyboard_batch_export(&batch, frame);
}

/* Drop the kernel queue too: reports carry no service generation. */
static void invalidate(reader_t * r)
{
    if(r->fd >= 0) close(r->fd);
    r->fd        = -1;
    r->requested = false;
    r->charge = r->level = 0;
    g_mutex_lock(&lock);
    pending = (keyboard_batch_t){.reset = true};
    g_mutex_unlock(&lock);
}

static void receive(const reader_t * r, const uint8_t * report, size_t size)
{
    const keyboard_reports_t * caps = &r->device.reports;
    if(escreen_monitor(report, size)) {
        if(!r->needs.keys || !caps->monitor_input) return;
    } else if(!r->state_input || !escreen_status(report, size) ||
              !(keyboard_indicator(report[1]) & r->needs.indicators))
        return;
    g_mutex_lock(&lock);
    keyboard_batch_receive(&pending, report, size);
    g_mutex_unlock(&lock);
}

static void battery(reader_t * r, const pgs_keyboard_t * k)
{
    uint8_t charge = k && k->has_level && !strcmp(k->sample, "Fresh") ? k->charge : PGS_CHARGE_UNKNOWN;
    uint8_t level  = charge ? k->level : 0;
    if(charge == r->charge && level == r->level) return;
    r->charge = charge;
    r->level  = level;
    g_mutex_lock(&lock);
    pending.charge = charge;
    pending.level  = level;
    pending.updated |= KEYBOARD_BATTERY;
    g_mutex_unlock(&lock);
}

static bool binding_changed(const pgs_snapshot_t * old, const pgs_snapshot_t * next)
{
    const pgs_keyboard_t *a = &old->keyboard, *b = &next->keyboard;
    return a->valid && (!b->valid || strcmp(old->epoch, next->epoch) || a->generation != b->generation ||
                        strcmp(a->port, b->port) || strcmp(a->instance, b->instance) || strcmp(a->link, b->link));
}

static void discover(reader_t * r, const pgs_keyboard_t * k, gint64 now)
{
    keyboard_info_t info;
    uart_hid_read(&info, "/sys");
    r->scan = now + G_USEC_PER_SEC;
    if(!uart_hid_same(&r->device, &info)) {
        invalidate(r);
        r->device = info;
    }
    if(r->fd >= 0 || info.state != KBD_ENUMERATED) return;

    /* A legacy/offline service still permits verified passive input.
     * Never combine a different service instance with this stream. */
    if(r->online && (!strcmp(k->link, "Ambiguous") ||
                     (*k->port && (strcmp(info.port, k->port) || strcmp(info.instance, k->instance)))))
        return;
    r->state_input =
        r->needs.indicators && info.reports.query_v1 && (!r->online || !k->has_protocol || k->protocol == 1);
    if(r->state_input || (r->needs.keys && info.reports.monitor_input)) r->fd = uart_hid_open(&info, false);
}

static void subscribe(reader_t * r, pgs_settings_t * client, pgs_snapshot_t * snapshot, gint64 now)
{
    bool changed = false;
    pgs_settings_event_t event;
    while(client && pgs_settings_poll(client, &event)) {
        changed |= binding_changed(snapshot, &event.snapshot);
        *snapshot = event.snapshot;
    }
    const pgs_keyboard_t * k = &snapshot->keyboard;
    bool online              = k->valid && pgs_settings_recent(client);
    if(changed || r->online != online) {
        invalidate(r);
        r->online = online;
        r->scan   = 0;
    }

    bool ready = online && !strcmp(k->link, "Ready");
    if(r->needs.keys || r->needs.indicators) {
        if(now >= r->scan) discover(r, k, now);
        ready = ready && r->device.state == KBD_ENUMERATED && !strcmp(r->device.port, k->port) &&
                !strcmp(r->device.instance, k->instance);
    }
    if(r->needs.battery) battery(r, ready ? k : NULL);
    if(!ready || r->requested) return;

    /* The service alone writes. Its theme group also refreshes the battery.
     * Never ask for that group before the private read queue exists. */
    if(r->state_input && r->fd >= 0)
        pgs_settings_keyboard_refresh(client, snapshot, PGS_KBD_THEME);
    else if(r->needs.battery && !r->needs.indicators)
        pgs_settings_keyboard_refresh(client, snapshot, PGS_KBD_BATTERY);
    else
        return;
    r->requested = true;
}

static gpointer reader(gpointer data)
{
    reader_t * r                         = data;
    pgs_settings_t * client              = r->needs.battery || r->needs.indicators ? pgs_settings_open() : NULL;
    g_autofree pgs_snapshot_t * snapshot = g_new0(pgs_snapshot_t, 1);
    gint64 refresh                       = 0;
    for(;;) {
        gint64 now = g_get_monotonic_time();
        if(client && now >= refresh) {
            pgs_settings_refresh(client);
            refresh = now + 5 * G_USEC_PER_SEC;
        }
        subscribe(r, client, snapshot, now);
        struct pollfd fds[] = {{quit_fd, POLLIN, 0}, {r->fd, POLLIN, 0}};
        if(poll(fds, 2, 100) < 0) {
            if(errno == EINTR) continue;
            break;
        }
        if(fds[0].revents) break;
        if(!fds[1].revents) continue;
        bool lost = fds[1].revents & (POLLERR | POLLHUP | POLLNVAL);
        for(int i = 0; i < 64 && !lost; i++) {
            uint8_t report[ESCREEN_READ_SIZE];
            ssize_t n = read(r->fd, report, sizeof(report));
            if(n < 0 && errno == EINTR) continue;
            if(n < 0 && errno == EAGAIN) break;
            if(n <= 0)
                lost = true;
            else
                receive(r, report, (size_t)n);
        }
        if(lost) {
            invalidate(r);
            r->device.state = KBD_UNAVAILABLE;
            r->scan         = g_get_monotonic_time() + G_USEC_PER_SEC;
        }
    }
    invalidate(r);
    if(client) pgs_settings_close(client);
    return NULL;
}

void keyboard_feed_stop(void)
{
    if(!thread) return;
    while(eventfd_write(quit_fd, 1) < 0 && errno == EINTR) {
    }
    g_thread_join(thread);
    thread = NULL;
    close(quit_fd);
    quit_fd = -1;
    pending = (keyboard_batch_t){0};
}

bool keyboard_feed_start(keyboard_needs_t needs)
{
    static reader_t session;
    static bool registered;
    if(thread || !(needs.keys || needs.indicators || needs.battery)) return true;
    quit_fd = eventfd(0, EFD_NONBLOCK | EFD_CLOEXEC);
    if(quit_fd < 0) return false;
    session = (reader_t){.needs = needs, .fd = -1};
    thread  = g_thread_try_new("theme-reader", reader, &session, NULL);
    if(!thread) {
        close(quit_fd);
        quit_fd = -1;
        return false;
    }
    if(!registered) registered = atexit(keyboard_feed_stop) == 0;
    return true;
}
#endif
