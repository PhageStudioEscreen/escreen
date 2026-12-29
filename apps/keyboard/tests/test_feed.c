/* Link the real reader against these two fakes, never a host bus or HID. */
#include "keyboard_hidraw.h"
#include "backend/common/uart_hid.h"
#include "pgs_settings.h"
#include <assert.h>
#include <glib.h>
#include <sys/socket.h>
#include <unistd.h>

static GAsyncQueue *snapshots, *peers;
static gint clients, scans, opens, hints[PGS_KBD_SCOPES], recent, denied;
static const keyboard_info_t device = {.state    = KBD_ENUMERATED,
                                       .port     = "serial0-0",
                                       .instance = "0013:0001:0001.0001",
                                       .reports  = {.monitor_input = true, .query_v1 = true}};
static const pgs_snapshot_t ready   = {.epoch    = "first",
                                       .keyboard = {.valid        = true,
                                                    .generation   = 1,
                                                    .link         = "Ready",
                                                    .port         = "serial0-0",
                                                    .instance     = "0013:0001:0001.0001",
                                                    .has_protocol = true,
                                                    .protocol     = 1,
                                                    .sample       = "Fresh",
                                                    .has_level    = true,
                                                    .level        = 61,
                                                    .charge       = PGS_CHARGE_IDLE}};

void uart_hid_read(keyboard_info_t * info, const char * root)
{
    assert(!strcmp(root, "/sys"));
    *info = device;
    g_atomic_int_inc(&scans);
}

bool uart_hid_same(const keyboard_info_t * a, const keyboard_info_t * b)
{
    return a->state == b->state && !strcmp(a->instance, b->instance);
}

int uart_hid_open(const keyboard_info_t * info, bool writer)
{
    assert(!writer && uart_hid_same(info, &device));
    g_atomic_int_inc(&opens);
    if(g_atomic_int_get(&denied)) return -1;
    int pair[2];
    assert(!socketpair(AF_UNIX, SOCK_SEQPACKET | SOCK_NONBLOCK | SOCK_CLOEXEC, 0, pair));
    g_async_queue_push(peers, GINT_TO_POINTER(pair[1] + 1));
    return pair[0];
}

pgs_settings_t * pgs_settings_open(void)
{
    g_atomic_int_inc(&clients);
    return (pgs_settings_t *)snapshots;
}

void pgs_settings_close(pgs_settings_t * client)
{
    assert(client);
    g_atomic_int_add(&clients, -1);
}

void pgs_settings_refresh(pgs_settings_t * client)
{
    assert(client);
}

bool pgs_settings_recent(pgs_settings_t * client)
{
    assert(client);
    return g_atomic_int_get(&recent);
}

bool pgs_settings_poll(pgs_settings_t * client, pgs_settings_event_t * event)
{
    pgs_snapshot_t * next = g_async_queue_try_pop((GAsyncQueue *)client);
    if(!next) return false;
    *event = (pgs_settings_event_t){.snapshot = *next};
    g_free(next);
    return true;
}

void pgs_settings_keyboard_refresh(pgs_settings_t * client, const pgs_snapshot_t * snapshot, pgs_keyboard_scope_t scope)
{
    assert(client && snapshot->keyboard.valid && !strcmp(snapshot->keyboard.link, "Ready"));
    assert(scope == PGS_KBD_BATTERY || scope == PGS_KBD_THEME);
    if(scope == PGS_KBD_THEME) assert(g_atomic_int_get(&opens) && !g_atomic_int_get(&denied));
    g_atomic_int_inc(&hints[scope]);
}

static void publish(pgs_snapshot_t value)
{
    pgs_snapshot_t * copy = g_new(pgs_snapshot_t, 1);
    *copy                 = value;
    g_async_queue_push(snapshots, copy);
}

static int peer(void)
{
    gpointer next = g_async_queue_timeout_pop(peers, 3 * G_USEC_PER_SEC);
    assert(next);
    return GPOINTER_TO_INT(next) - 1;
}

static keyboard_frame_t take(void)
{
    keyboard_frame_t b;
    gint64 deadline = g_get_monotonic_time() + 3 * G_USEC_PER_SEC;
    do {
        keyboard_feed_take(&b);
        if(b.count || b.updated || b.reset) return b;
        g_usleep(1000);
    } while(g_get_monotonic_time() < deadline);
    g_error("feed timed out");
}

static void wait_hints(pgs_keyboard_scope_t scope, int expected)
{
    gint64 deadline = g_get_monotonic_time() + 3 * G_USEC_PER_SEC;
    while(g_atomic_int_get(&hints[scope]) < expected && g_get_monotonic_time() < deadline) g_usleep(1000);
    assert(g_atomic_int_get(&hints[scope]) == expected);
}

static void stop(void)
{
    keyboard_feed_stop();
    keyboard_feed_stop();
    keyboard_frame_t b;
    keyboard_feed_take(&b);
    assert(!b.reset && !b.count && !b.updated && !clients);
    assert(!g_async_queue_length(peers) && !g_async_queue_length(snapshots));
    scans = opens = 0;
    memset(hints, 0, sizeof(hints));
}

static void send_reports(int fd)
{
    uint8_t key[8]                            = {ESCREEN_REPORT_ID_MONITOR_INPUT, 4, [7] = 1};
    const uint8_t status[ESCREEN_STATE_SIZE]  = {ESCREEN_REPORT_ID_ESCREEN_INPUT, id_scr_get_wpm, 77};
    const uint8_t battery[ESCREEN_STATE_SIZE] = {ESCREEN_REPORT_ID_ESCREEN_INPUT, id_scr_get_bat, 2, 99};
    const uint8_t layer[ESCREEN_STATE_SIZE]   = {ESCREEN_REPORT_ID_ESCREEN_INPUT, id_scr_get_layer, 3};
    assert(send(fd, battery, sizeof(battery), 0) == sizeof(battery));
    assert(send(fd, layer, sizeof(layer), 0) == sizeof(layer));
    assert(send(fd, key, sizeof(key) - 1, 0) == sizeof(key) - 1);
    key[7] = 0;
    assert(send(fd, key, sizeof(key), 0) == sizeof(key));
    key[7] = 1;
    assert(send(fd, key, sizeof(key), 0) == sizeof(key));
    assert(send(fd, status, sizeof(status), 0) == sizeof(status));
}

static void projection(void)
{
    keyboard_batch_t batch                      = {.reset = true};
    const uint8_t reports[][ESCREEN_STATE_SIZE] = {
        {ESCREEN_REPORT_ID_ESCREEN_INPUT, id_scr_get_macro, 2, 1, 0},
        {ESCREEN_REPORT_ID_ESCREEN_INPUT, id_scr_get_layer, 0xff},
        {ESCREEN_REPORT_ID_ESCREEN_INPUT, id_scr_get_layer, 7},
        {ESCREEN_REPORT_ID_ESCREEN_INPUT, id_scr_get_led, 2},
        {ESCREEN_REPORT_ID_ESCREEN_INPUT, id_scr_get_output, 1, 3, 1, 2, 3, 4, 5, 6},
        {ESCREEN_REPORT_ID_ESCREEN_INPUT, id_scr_get_wpm, 0},
        {ESCREEN_REPORT_ID_ESCREEN_INPUT, id_scr_get_bat, 2, 99},
    };
    for(unsigned i = 0; i < G_N_ELEMENTS(reports); ++i) keyboard_batch_receive(&batch, reports[i], sizeof(reports[i]));
    keyboard_frame_t frame;
    keyboard_batch_export(&batch, &frame);
    assert(frame.reset &&
           frame.updated == (KEYBOARD_MACRO | KEYBOARD_LAYER | KEYBOARD_LOCKS | KEYBOARD_OUTPUT | KEYBOARD_WPM));
    assert(frame.layer == 7 && frame.macro == 2 && frame.slot1 && !frame.slot2);
    assert(frame.caps_lock && !frame.num_lock && !frame.wpm && !frame.level);
    assert(frame.mode == 1 && frame.target == 3 && !memcmp(frame.outputs, reports[4] + 4, sizeof(frame.outputs)));
}

static void subscriptions(void)
{
    keyboard_feed_start((keyboard_needs_t){0});
    assert(!clients && !opens);
    stop();

    publish(ready);
    keyboard_feed_start((keyboard_needs_t){.battery = true});
    wait_hints(PGS_KBD_BATTERY, 1);
    keyboard_frame_t b = take();
    assert(b.updated == KEYBOARD_BATTERY && b.level == 61);
    pgs_snapshot_t stale = ready;
    strcpy(stale.keyboard.sample, "Stale");
    stale.keyboard.has_level = false;
    stale.keyboard.charge    = PGS_CHARGE_UNKNOWN;
    stale.keyboard.level     = 0;
    publish(stale);
    b = take();
    assert(b.updated == KEYBOARD_BATTERY && !b.charge && !b.level);
    assert(!g_atomic_int_get(&scans) && !g_atomic_int_get(&opens) && !g_atomic_int_get(&hints[PGS_KBD_THEME]));
    stop();

    keyboard_feed_start((keyboard_needs_t){.keys = true});
    int fd = peer();
    assert(take().reset && !g_atomic_int_get(&clients));
    send_reports(fd);
    b = take();
    assert(b.count == 1 && !b.updated);
    stop();
    close(fd);

    publish(ready);
    keyboard_feed_start((keyboard_needs_t){.keys = true, .battery = true});
    fd = peer();
    wait_hints(PGS_KBD_BATTERY, 1);
    assert(take().level == 61);
    send_reports(fd);
    b = take();
    assert(b.count == 1 && !b.updated && !g_atomic_int_get(&hints[PGS_KBD_THEME]));
    stop();
    close(fd);

    publish(ready);
    keyboard_feed_start((keyboard_needs_t){.indicators = KEYBOARD_WPM});
    fd = peer();
    wait_hints(PGS_KBD_THEME, 1);
    assert(take().reset);
    send_reports(fd);
    b = take();
    assert(!b.count && b.updated == KEYBOARD_WPM && b.wpm == 77);
    stop();
    close(fd);
}

static void recovery(void)
{
    keyboard_needs_t all = {.keys = true, .battery = true, .indicators = KEYBOARD_WPM};
    g_atomic_int_set(&denied, 1);
    publish(ready);
    keyboard_feed_start(all);
    keyboard_frame_t b = take();
    if(!b.updated) b = take();
    assert(b.level == 61 && !g_atomic_int_get(&hints[PGS_KBD_THEME]));
    g_atomic_int_set(&denied, 0);
    int fd = peer();
    wait_hints(PGS_KBD_THEME, 1);

    publish(ready);
    send_reports(fd);
    pgs_snapshot_t other = ready;
    other.keyboard.generation++;
    strcpy(other.keyboard.port, "serial1-0");
    publish(other);
    do {
        b = take();
    } while(!b.reset);
    assert(!b.count && !b.updated);
    close(fd);
    publish(ready);
    fd = peer();
    wait_hints(PGS_KBD_THEME, 2);
    assert(take().level == 61);

    g_atomic_int_set(&recent, 0);
    int previous = fd;
    fd           = peer();
    close(previous);
    b = take();
    assert(b.reset && !b.updated);
    send_reports(fd);
    b = take();
    assert(!b.level && (b.updated || b.count));
    g_atomic_int_set(&recent, 1);
    int next = peer();
    close(fd);
    wait_hints(PGS_KBD_THEME, 3);
    assert(take().level == 61);

    close(next);
    b = take();
    assert(b.reset && !b.count && !b.updated);
    fd = peer();
    wait_hints(PGS_KBD_THEME, 4);
    assert(take().level == 61);
    /* Rebinding without changing the port and service restarts must also
     * retire the old queue. A legacy snapshot permits passive input only. */
    pgs_snapshot_t current = ready;
    current.keyboard.generation++;
    publish(current);
    next = peer();
    close(fd);
    wait_hints(PGS_KBD_THEME, 5);
    assert(take().reset);
    strcpy(current.epoch, "second");
    publish(current);
    fd = peer();
    close(next);
    wait_hints(PGS_KBD_THEME, 6);
    assert(take().reset);
    publish((pgs_snapshot_t){.epoch = "legacy"});
    next = peer();
    close(fd);
    b = take();
    assert(b.reset && !b.updated);
    send_reports(next);
    b = take();
    assert((b.count || b.updated) && !b.level && g_atomic_int_get(&hints[PGS_KBD_THEME]) == 6);
    stop();
    close(next);
}

int main(void)
{
    snapshots = g_async_queue_new_full(g_free);
    peers     = g_async_queue_new();
    g_atomic_int_set(&recent, 1);
    projection();
    subscriptions();
    recovery();
    g_async_queue_unref(peers);
    g_async_queue_unref(snapshots);
    return 0;
}
