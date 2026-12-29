#include "pgs_settings.h"
#include "wire.h"

typedef struct
{
    char epoch[64];
    uint32_t revision;
    unsigned mask, job;
    preferences_t values;
} request_t;

struct pgs_settings
{
    GThread * thread;
    GMainContext * context;
    GCancellable * cancel;
    GAsyncQueue *requests, *events;
    unsigned serial, pending;
    gint refresh;
    /* Worker only */
    GDBusConnection * bus;
    char * owner;
    pgs_snapshot_t last;
    pgs_settings_result_t status;
};

static bool parse_snapshot(GVariant * reply, pgs_snapshot_t * out)
{
    const char *epoch, *state, *source, *reason;
    guint32 schema;
    gboolean reset, internal, policy;
    g_autoptr(GVariant) values = NULL, caps = NULL, keys = NULL;
    g_variant_get(reply, "(&suu&s&s&s@a{sv}@a{sv}@asb)", &epoch, &schema, &out->prefs.revision, &state, &source,
                  &reason, &values, &caps, &keys, &reset);
    if(schema != PREF_SCHEMA || !*epoch || strlen(epoch) >= sizeof(out->epoch) ||
       !g_variant_lookup(caps, "battery.internal", "b", &internal) ||
       !g_variant_lookup(caps, "microphone.policy_valid", "b", &policy))
        return false;
    g_autoptr(GVariant) list = g_variant_lookup_value(caps, "microphone.excluded_inputs", G_VARIANT_TYPE("a(si)"));
    if(!list || g_variant_n_children(list) > G_N_ELEMENTS(out->excluded)) return false;
    for(unsigned i = 0; i < g_variant_n_children(list); i++) {
        const char * card;
        int device;
        g_variant_get_child(list, i, "(&si)", &card, &device);
        if(!*card || strlen(card) >= sizeof(out->excluded[i].card) || device < -1 || device > 255) return false;
        strcpy(out->excluded[i].card, card);
        out->excluded[i].device = device;
        out->excluded_count++;
    }
    unsigned mask;
    if(!pref_unpack(values, &out->prefs, &mask)) return false;
    out->has_values = strcmp(source, "none") != 0;
    if(out->has_values ? (mask != PREF_ALL || !pref_valid(&out->prefs)) : mask != 0) return false;
    bool ready = !strcmp(state, "Ready") || !strcmp(state, "Recovered");
    if(ready && (!out->has_values || !out->prefs.revision)) return false;
    if(!ready && strcmp(state, "ReadOnly") && strcmp(state, "NeedsReset") && strcmp(state, "Uncertain")) return false;
    GVariantIter iter;
    const char * key;
    g_variant_iter_init(&iter, keys);
    while(g_variant_iter_next(&iter, "&s", &key)) {
        int i = pref_index(key);
        if(!ready || i < 0 || (out->writable & PREF_BIT(i))) return false;
        out->writable |= PREF_BIT(i);
    }
    strcpy(out->epoch, epoch);
    g_strlcpy(out->state, state, sizeof(out->state));
    g_strlcpy(out->source, source, sizeof(out->source));
    g_strlcpy(out->reason, reason, sizeof(out->reason));
    out->can_reset    = reset && (ready || !strcmp(state, "NeedsReset"));
    out->internal     = internal;
    out->policy_valid = policy;
    display_unpack(caps, &out->display);
    return true;
}

static pgs_settings_result_t classify(GError * error, bool write)
{
    g_autofree char * name = g_dbus_error_get_remote_error(error);
    if(name) {
        if(!strcmp(name, SETTINGS_ERROR "HardwareFailed")) return PGS_SETTINGS_HARDWARE_FAILED;
        if(!strcmp(name, SETTINGS_ERROR "Conflict")) return PGS_SETTINGS_CONFLICT;
        if(!strcmp(name, SETTINGS_ERROR "InvalidChange")) return PGS_SETTINGS_INVALID;
        if(!strcmp(name, SETTINGS_ERROR "AccessDenied") || !strcmp(name, "org.freedesktop.DBus.Error.AccessDenied"))
            return PGS_SETTINGS_DENIED;
        if(!strcmp(name, SETTINGS_ERROR "ReadOnly")) return PGS_SETTINGS_READ_ONLY;
        if(!strcmp(name, SETTINGS_ERROR "WriteFailed")) return PGS_SETTINGS_WRITE_FAILED;
        if(!strcmp(name, SETTINGS_ERROR "NotReady")) return PGS_SETTINGS_OFFLINE;
        if(!strcmp(name, "org.freedesktop.DBus.Error.UnknownMethod")) return PGS_SETTINGS_INCOMPATIBLE;
    }
    return write ? PGS_SETTINGS_UNCERTAIN : PGS_SETTINGS_OFFLINE;
}

static GVariant * invoke(pgs_settings_t * c, const char * method, GVariant * params, const char * type, GError ** error)
{
    return g_dbus_connection_call_sync(c->bus, c->owner, SETTINGS_OBJECT, SETTINGS_BUS, method, params,
                                       G_VARIANT_TYPE(type), G_DBUS_CALL_FLAGS_NO_AUTO_START, 2500, c->cancel, error);
}

static char * owner(pgs_settings_t * c)
{
    g_autoptr(GVariant) reply = g_dbus_connection_call_sync(
        c->bus, "org.freedesktop.DBus", "/org/freedesktop/DBus", "org.freedesktop.DBus", "GetNameOwner",
        g_variant_new("(s)", SETTINGS_BUS), G_VARIANT_TYPE("(s)"), G_DBUS_CALL_FLAGS_NONE, 1000, c->cancel, NULL);
    char * name = NULL;
    if(reply) g_variant_get(reply, "(s)", &name);
    return name;
}

static pgs_settings_result_t read_snapshot(pgs_settings_t * c, pgs_snapshot_t * snapshot)
{
    g_free(c->owner);
    c->owner = c->bus ? owner(c) : NULL;
    if(!c->owner) return PGS_SETTINGS_OFFLINE;
    g_autoptr(GError) error   = NULL;
    g_autoptr(GVariant) reply = invoke(c, "GetSnapshot", NULL, SETTINGS_REPLY, &error);
    if(!reply) return classify(error, false);
    g_autofree char * current = owner(c);
    if(g_strcmp0(current, c->owner)) return PGS_SETTINGS_OFFLINE;
    if(!parse_snapshot(reply, snapshot)) return PGS_SETTINGS_INCOMPATIBLE;
    if(!strcmp(c->last.epoch, snapshot->epoch)) {
        if(snapshot->prefs.revision < c->last.prefs.revision)
            *snapshot = c->last;
        else if(snapshot->display.valid && snapshot->display.sequence < c->last.display.sequence)
            snapshot->display = c->last.display;
    }
    return PGS_SETTINGS_OK;
}

static pgs_settings_result_t submit(pgs_settings_t * c, const request_t * r, uint32_t * revision)
{
    if(!c->bus || !c->owner) return PGS_SETTINGS_OFFLINE;
    if(strcmp(c->last.epoch, r->epoch)) return PGS_SETTINGS_CONFLICT;
    g_autoptr(GError) error   = NULL;
    GVariant * params         = r->mask
                                    ? g_variant_new("(su@a{sv})", r->epoch, r->revision, pref_dictionary(&r->values, r->mask))
                                    : g_variant_new("(su)", r->epoch, r->revision);
    g_autoptr(GVariant) reply = invoke(c, r->mask ? "Apply" : "Reset", params, "(u)", &error);
    if(!reply) return classify(error, true);
    g_variant_get(reply, "(u)", revision);
    return PGS_SETTINGS_OK;
}

static bool same_snapshot(const pgs_snapshot_t * a, const pgs_snapshot_t * b)
{
    if(strcmp(a->epoch, b->epoch) || strcmp(a->state, b->state) || strcmp(a->source, b->source) ||
       strcmp(a->reason, b->reason) || a->prefs.revision != b->prefs.revision || pref_diff(&a->prefs, &b->prefs) ||
       a->writable != b->writable || a->can_reset != b->can_reset || a->internal != b->internal ||
       a->has_values != b->has_values || a->policy_valid != b->policy_valid || a->excluded_count != b->excluded_count ||
       a->display.sequence != b->display.sequence || !pgs_display_equal(&a->display, &b->display))
        return false;
    for(unsigned i = 0; i < a->excluded_count; i++)
        if(a->excluded[i].device != b->excluded[i].device || strcmp(a->excluded[i].card, b->excluded[i].card))
            return false;
    return true;
}

static void update(pgs_settings_t * c, const request_t * r)
{
    pgs_settings_event_t event = {0};
    if(r) {
        event.job    = r->job;
        event.result = submit(c, r, &event.revision);
    }
    pgs_settings_result_t status = read_snapshot(c, &event.snapshot);
    if(status != PGS_SETTINGS_OK) event.snapshot = (pgs_snapshot_t){0};
    if(!r) {
        if(status == c->status && same_snapshot(&c->last, &event.snapshot)) return;
        event.result = status;
    } else if(event.result == PGS_SETTINGS_OK && (status != PGS_SETTINGS_OK || strcmp(event.snapshot.epoch, r->epoch) ||
                                                  event.snapshot.prefs.revision < event.revision))
        event.result = PGS_SETTINGS_UNCERTAIN;
    c->status                   = status;
    c->last                     = event.snapshot;
    pgs_settings_event_t * copy = g_new(pgs_settings_event_t, 1);
    *copy                       = event;
    g_async_queue_push(c->events, copy);
}

static void changed(GDBusConnection * bus, const gchar * sender, const gchar * path, const gchar * iface,
                    const gchar * signal, GVariant * params, gpointer user)
{
    (void)path;
    (void)iface;
    (void)params;
    pgs_settings_t * c = user;
    if(bus == c->bus && (!strcmp(signal, "NameOwnerChanged") || !g_strcmp0(c->owner, sender)))
        g_atomic_int_set(&c->refresh, 1);
}

static gboolean retry(gpointer data)
{
    pgs_settings_t * c = data;
    if(c->status != PGS_SETTINGS_OK || !c->bus || g_dbus_connection_is_closed(c->bus)) g_atomic_int_set(&c->refresh, 1);
    return G_SOURCE_CONTINUE;
}

static gpointer worker(gpointer data)
{
    pgs_settings_t * c = data;
    g_main_context_push_thread_default(c->context);
    GSource * timer = g_timeout_source_new(1000);
    g_source_set_callback(timer, retry, c, NULL);
    g_source_attach(timer, c->context);
    guint names = 0, signals = 0;
    while(!g_cancellable_is_cancelled(c->cancel)) {
        if(!c->bus && g_atomic_int_get(&c->refresh)) {
            c->bus = settings_connect(c->cancel);
            if(c->bus) {
                names   = g_dbus_connection_signal_subscribe(c->bus, "org.freedesktop.DBus", "org.freedesktop.DBus",
                                                             "NameOwnerChanged", "/org/freedesktop/DBus", SETTINGS_BUS, 0,
                                                             changed, c, NULL);
                signals = g_dbus_connection_signal_subscribe(c->bus, NULL, SETTINGS_BUS, "Changed", SETTINGS_OBJECT,
                                                             NULL, 0, changed, c, NULL);
            }
        }
        request_t * r = g_async_queue_try_pop(c->requests);
        if(g_atomic_int_compare_and_exchange(&c->refresh, 1, 0) || r) update(c, r);
        g_free(r);
        if(c->bus && g_dbus_connection_is_closed(c->bus)) {
            g_dbus_connection_signal_unsubscribe(c->bus, names);
            g_dbus_connection_signal_unsubscribe(c->bus, signals);
            g_clear_object(&c->bus);
            g_clear_pointer(&c->owner, g_free);
            g_atomic_int_set(&c->refresh, 1);
        }
        if(!g_cancellable_is_cancelled(c->cancel))
            g_main_context_iteration(c->context, !g_atomic_int_get(&c->refresh) && !g_async_queue_length(c->requests));
    }
    if(c->bus) {
        g_dbus_connection_signal_unsubscribe(c->bus, names);
        g_dbus_connection_signal_unsubscribe(c->bus, signals);
        g_dbus_connection_close_sync(c->bus, NULL, NULL);
        g_object_unref(c->bus);
    }
    g_free(c->owner);
    g_source_destroy(timer);
    g_source_unref(timer);
    while(g_main_context_pending(c->context)) g_main_context_iteration(c->context, FALSE);
    g_main_context_pop_thread_default(c->context);
    return NULL;
}

pgs_settings_t * pgs_settings_open(void)
{
    pgs_settings_t * c = g_new0(pgs_settings_t, 1);
    c->context         = g_main_context_new();
    c->requests        = g_async_queue_new_full(g_free);
    c->events          = g_async_queue_new_full(g_free);
    c->cancel          = g_cancellable_new();
    c->refresh         = 1;
    c->thread          = g_thread_new("settings", worker, c);
    return c;
}

void pgs_settings_refresh(pgs_settings_t * c)
{
    g_atomic_int_set(&c->refresh, 1);
    g_main_context_wakeup(c->context);
}

bool pgs_settings_poll(pgs_settings_t * c, pgs_settings_event_t * event)
{
    pgs_settings_event_t * next = g_async_queue_try_pop(c->events);
    if(!next) return false;
    *event = *next;
    g_free(next);
    if(event->job) c->pending = 0;
    return true;
}

static unsigned enqueue(pgs_settings_t * c, const pgs_snapshot_t * base, const preferences_t * p, unsigned mask)
{
    if(c->pending || !base->epoch[0]) return 0;
    request_t * r = g_new0(request_t, 1);
    if(!++c->serial) ++c->serial;
    c->pending = r->job = c->serial;
    g_strlcpy(r->epoch, base->epoch, sizeof(r->epoch));
    r->revision = base->prefs.revision;
    r->mask     = mask;
    if(p) r->values = *p;
    g_async_queue_push(c->requests, r);
    g_main_context_wakeup(c->context);
    return c->pending;
}

unsigned pgs_settings_apply(pgs_settings_t * c, const pgs_snapshot_t * base, const preferences_t * p, unsigned mask)
{
    if(!mask || (mask & ~base->writable)) return 0;
    return enqueue(c, base, p, mask);
}

unsigned pgs_settings_reset(pgs_settings_t * c, const pgs_snapshot_t * base)
{
    return base->can_reset ? enqueue(c, base, NULL, 0) : 0;
}

void pgs_settings_close(pgs_settings_t * c)
{
    g_cancellable_cancel(c->cancel);
    g_main_context_wakeup(c->context);
    g_thread_join(c->thread);
    g_object_unref(c->cancel);
    g_async_queue_unref(c->requests);
    g_async_queue_unref(c->events);
    g_main_context_unref(c->context);
    g_free(c);
}
