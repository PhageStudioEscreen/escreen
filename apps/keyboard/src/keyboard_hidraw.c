#include "keyboard_hidraw.h"

#if defined(PC_SIM) && PC_SIM
void keyboard_hidraw_init(void)
{}
void keyboard_hidraw_close(void)
{}
void keyboard_hidraw_take(keyboard_batch_t * batch)
{
    *batch = (keyboard_batch_t){0};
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

void keyboard_hidraw_take(keyboard_batch_t * batch)
{
    g_mutex_lock(&lock);
    *batch  = pending;
    pending = (keyboard_batch_t){0};
    g_mutex_unlock(&lock);
}

static void invalidate(void)
{
    g_mutex_lock(&lock);
    pending = (keyboard_batch_t){.reset = true};
    g_mutex_unlock(&lock);
}

static void receive(const keyboard_reports_t * caps, const uint8_t * report, size_t size)
{
    if(!((caps->monitor_input && escreen_monitor(report, size)) || (caps->query_v1 && escreen_status(report, size))))
        return;
    g_mutex_lock(&lock);
    keyboard_batch_receive(&pending, report, size);
    g_mutex_unlock(&lock);
}

static void battery(unsigned state, unsigned level)
{
    unsigned i = id_scr_get_bat - id_scr_get_macro;
    g_mutex_lock(&lock);
    pending.fields[i][0] = state;
    pending.fields[i][1] = level;
    pending.updated |= 1u << i;
    g_mutex_unlock(&lock);
}

static gpointer reader(gpointer unused)
{
    (void)unused;
    pgs_settings_t * client              = pgs_settings_open();
    g_autofree pgs_snapshot_t * snapshot = g_new0(pgs_snapshot_t, 1);
    keyboard_info_t selected             = {0};
    int fd                               = -1;
    gint64 scan = 0, refresh = 0;
    bool requested       = false;
    unsigned last_charge = 0, last_level = 0;
    for(;;) {
        gint64 now = g_get_monotonic_time();
        if(now >= scan) {
            keyboard_info_t info;
            uart_hid_read(&info, "/sys");
            scan = now + G_USEC_PER_SEC;
            if(!uart_hid_same(&selected, &info)) {
                if(fd >= 0) close(fd);
                fd       = -1;
                selected = info;
                invalidate();
                requested   = false;
                last_charge = last_level = 0;
            }
            if(fd < 0 && selected.state == KBD_ENUMERATED) fd = uart_hid_open(&selected, false);
        }
        if(now >= refresh) {
            pgs_settings_refresh(client);
            refresh = now + 5 * G_USEC_PER_SEC;
        }
        pgs_settings_event_t event;
        while(pgs_settings_poll(client, &event)) {
            if(strcmp(event.snapshot.epoch, snapshot->epoch) ||
               snapshot->keyboard.generation != event.snapshot.keyboard.generation) {
                if(snapshot->keyboard.valid && event.snapshot.keyboard.valid) {
                    invalidate();
                    last_charge = last_level = 0;
                }
                requested = false;
            }
            *snapshot = event.snapshot;
        }
        const pgs_keyboard_t * k = &snapshot->keyboard;
        bool match               = fd >= 0 && k->valid && pgs_settings_recent(client) && !strcmp(k->link, "Ready") &&
                     !strcmp(selected.port, k->port) && !strcmp(selected.instance, k->instance);
        if(match && !requested) {
            /* The local read queue exists BEFORE initial queries are issued. */
            pgs_settings_keyboard_refresh(client, snapshot, PGS_KBD_THEME);
            requested = true;
        }
        unsigned charge = match && k->has_level ? k->charge : 0;
        unsigned level  = charge ? k->level : 0;
        if(charge != last_charge || level != last_level) {
            battery(charge, level);
            last_charge = charge;
            last_level  = level;
        }
        struct pollfd fds[] = {{quit_fd, POLLIN, 0}, {fd, POLLIN, 0}};
        if(poll(fds, 2, 100) < 0) {
            if(errno == EINTR) continue;
            break;
        }
        if(fds[0].revents) break;
        if(!fds[1].revents) continue;
        bool lost = fds[1].revents & (POLLERR | POLLHUP | POLLNVAL);
        for(int i = 0; i < 64 && !lost; i++) {
            uint8_t data[ESCREEN_READ_SIZE];
            ssize_t n = read(fd, data, sizeof(data));
            if(n < 0 && errno == EINTR) continue;
            if(n < 0 && errno == EAGAIN) break;
            if(n <= 0)
                lost = true;
            else
                receive(&selected.reports, data, (size_t)n);
        }
        if(lost) {
            close(fd);
            fd          = -1;
            scan        = now + G_USEC_PER_SEC;
            requested   = false;
            last_charge = last_level = 0;
            invalidate();
        }
    }
    if(fd >= 0) close(fd);
    pgs_settings_close(client);
    return NULL;
}

void keyboard_hidraw_close(void)
{
    if(!thread) return;
    while(eventfd_write(quit_fd, 1) < 0 && errno == EINTR) {
    }
    g_thread_join(thread);
    thread = NULL;
    close(quit_fd);
    quit_fd = -1;
}

void keyboard_hidraw_init(void)
{
    if(thread) return;
    quit_fd = eventfd(0, EFD_NONBLOCK | EFD_CLOEXEC);
    if(quit_fd < 0) return;
    thread = g_thread_new("theme-reader", reader, NULL);
    atexit(keyboard_hidraw_close);
}
#endif
