#include "display.h"
#include <string.h>
#include <poll.h>
#include <sys/eventfd.h>
#include <time.h>
#include <unistd.h>

#define SET(field, value) g_strlcpy((field), (value), sizeof(field))

unsigned display_target(panel_rule_t rule, const preferences_t * p, uint64_t idle_us, bool dim, bool off)
{
    const uint32_t * v = p->value;
    uint64_t seconds   = idle_us / G_USEC_PER_SEC;
    if(off && v[PREF_OFF_TIMEOUT] && seconds >= v[PREF_OFF_TIMEOUT]) return 0;
    if(dim && v[PREF_DIM_TIMEOUT] && seconds >= v[PREF_DIM_TIMEOUT]) return panel_map(rule, v[PREF_DIM]);
    return panel_map(rule, v[PREF_BRIGHTNESS]);
}

static void publish(display_t * d, pgs_display_t * next)
{
    if(!pgs_display_equal(next, &d->snapshot)) {
        next->sequence = d->snapshot.sequence + 1;
        d->snapshot    = *next;
    }
}

static void failed(pgs_display_t * s, const char * reason)
{
    SET(s->status, "Failed");
    SET(s->reason, reason);
    s->can_dim = s->can_off = false;
}

static bool write_target(display_t * d, pgs_display_t * s, unsigned raw)
{
    s->has_request   = true;
    s->requested_raw = raw;
    /* A short write or a failed readback can still leave the panel dark.
     * Keep this obligation even when a later probe clears the snapshot. */
    if(!raw) {
        /* Do not wait for the next D-Bus notification tick to disarm
         * background queries; the writer never takes our display mutex. */
        g_atomic_int_set(d->inhibit_queries, 1);
        d->blank_pending = true;
    }
    const char * error = panel_write(&d->panel, d->rule, raw, s);
    if(error) {
        failed(s, error);
        return false;
    }
    if(raw) {
        d->blank_pending = false;
        g_atomic_int_set(d->inhibit_queries, 0);
    }
    SET(s->status, d->rule.readback == READ_HARDWARE && raw ? "Verified" : "Accepted");
    s->reason[0] = 0;
    return true;
}

static void configure(display_t * d, const store_t * s)
{
    bool automatic = s->state == READY || s->state == RECOVERED;
    if(automatic && !d->automatic) d->input.last = display_time();
    d->prefs     = s->current;
    d->automatic = automatic;
    if(s->state == UNCERTAIN || s->state == NEEDS_RESET) d->prefs.revision = 0;
}

/* One mutex serializes the physical writer. The storage worker releases it
 * before syncing the file: a wake must not wait for flash I/O. */
static void reconcile(display_t * d, bool force)
{
    if(!d->rule.kind) return;
    int64_t now        = display_time();
    pgs_display_t next = d->snapshot;
    if(d->rule.dim || d->rule.off) activity_update(&d->input, now);
    bool probing = force || now >= d->next_probe;
    if(probing) {
        d->next_probe = now + G_USEC_PER_SEC;
        panel_t found;
        const char * error = panel_find(&found, d->rule);
        if(error) {
            panel_close(&d->panel);
            activity_release(&d->input);
            next.can_set = next.can_dim = next.can_off = false;
            next.has_request = next.has_observation = false;
            next.requested_raw = next.observed_raw = 0;
            SET(next.mode, "Active");
            SET(next.status, "Waiting");
            SET(next.reason, error);
            publish(d, &next);
            return;
        }
        if(!panel_same(&found, &d->panel)) {
            /* DRM handover can briefly unblank the very same panel.
             * Reapply the current target without restarting its idle clock. */
            if(strcmp(next.reason, "NotPrepared") || found.inode != d->panel.inode || found.device != d->panel.device)
                d->input.last = now;
            force = true;
        }
        panel_close(&d->panel);
        d->panel = found;
        unsigned cached;
        /* Defaults are a reference, not a committed brightness. Do not
         * overwrite a visible boot level before initialization/recovery. */
        if(panel_cached(&found, &cached) && cached <= d->rule.max) {
            if(!d->prefs.revision && cached >= d->rule.min && !d->input.shielded && !next.has_request) {
                next.can_set = next.can_dim = next.can_off = false;
                SET(next.status, "PreferencesOnly");
                SET(next.reason, "NoTrustedPreferences");
                publish(d, &next);
                return;
            }
            if(cached != next.requested_raw) force = true;
        } else {
            force = true;
        }
    }
    if(d->panel.dir < 0 || (!d->prefs.revision && !strcmp(next.reason, "NoTrustedPreferences") && !probing)) return;
    next.can_set    = true;
    bool safe       = d->automatic && d->input.reliable;
    unsigned normal = d->prefs.revision ? panel_map(d->rule, d->prefs.value[PREF_BRIGHTNESS]) : d->rule.rescue;
    next.can_dim    = safe && d->rule.dim && panel_map(d->rule, d->prefs.value[PREF_DIM]) < normal;
    next.can_off    = safe && d->rule.off && d->input.safe && d->supervised && d->input.foreground > 0;
    if(d->input.shielded && !next.can_off) d->input.last = now;
    bool awake = d->input.held || d->input.waking || !safe;
    unsigned raw =
        awake ? normal : display_target(d->rule, &d->prefs, MAX(now - d->input.last, 0), next.can_dim, next.can_off);
    if(d->provisional) {
        /* Timers cannot override a prepared level while fsync is in
         * progress. An actual wake may still restore the prior main level. */
        if(!strcmp(next.mode, "Active") || raw != normal) return;
    }
    /* Avoid resuming a failed idle action before restoring visibility. */
    if(!strcmp(next.status, "Failed")) raw = normal;
    if(!raw && !activity_shield(&d->input, now)) {
        next.can_off = false;
        raw          = normal;
        SET(next.reason, "NoWakeSource");
    }
    if(raw && d->input.shielded) d->input.waking = true;
    SET(next.mode, !raw ? "Off" : raw == normal ? "Active" : "Dimmed");
    if(force || !next.has_request || raw != next.requested_raw || (!strcmp(next.status, "Failed") && probing)) {
        if(!write_target(d, &next, raw)) {
            /* Never leave the screen at the failed dark target. */
            const char * why = !raw || raw != normal ? "IdleFailed" : "RestoreFailed";
            if(raw != normal && !write_target(d, &next, normal)) why = "RestoreFailed";
            SET(next.mode, "Active");
            failed(&next, why);
            d->input.last   = now;
            d->input.waking = d->input.shielded;
        }
    }
    activity_finish_wake(&d->input, now);
    if(!strcmp(next.status, "Failed")) next.can_dim = next.can_off = false;
    if(d->automatic && ((d->rule.off && !next.can_off) || (d->rule.dim && !safe)) && strcmp(next.status, "Failed"))
        SET(next.reason, d->rule.off && !d->supervised               ? "NoGuard"
                         : d->input.safe && d->input.foreground <= 0 ? "NoForeground"
                                                                     : "NoWakeSource");
    else if(d->automatic && d->rule.dim && !next.can_dim && strcmp(next.status, "Failed"))
        SET(next.reason, "SameLevel");
    else if(!strcmp(next.reason, "NoWakeSource") || !strcmp(next.reason, "NoGuard") ||
            !strcmp(next.reason, "SameLevel") || !strcmp(next.reason, "NoForeground"))
        next.reason[0] = 0;
    publish(d, &next);
}

/* Sleep until input, a new preference, or the next absolute deadline.
 * One-second health checks are also the guard heartbeat. Only the fake
 * clock needs polling: test fixtures have no real evdev descriptors. */
static int wait_ms(const display_t * d)
{
#ifdef SETTINGS_TEST
    (void)d;
    return 20;
#else
    int64_t now  = display_time();
    int64_t next = MIN(now + G_USEC_PER_SEC, d->next_probe);
    if(d->rule.dim || d->rule.off) next = MIN(next, d->input.next_scan);
    if(d->input.reliable && !d->input.held && d->automatic && !d->provisional) {
        const int fields[] = {PREF_DIM_TIMEOUT, PREF_OFF_TIMEOUT};
        for(unsigned i = 0; i < G_N_ELEMENTS(fields); i++) {
            int64_t interval = (int64_t)d->prefs.value[fields[i]] * G_USEC_PER_SEC;
            int64_t deadline = d->input.last + interval;
            if(interval && deadline > now) next = MIN(next, deadline);
        }
    }
    return MAX(1, (next - now + 999) / 1000);
#endif
}

static void wake_worker(display_t * d)
{
    if(d->wake_fd >= 0) {
        eventfd_t one = 1;
        while(eventfd_write(d->wake_fd, one) < 0 && errno == EINTR) {
        }
    }
}

static bool resumed(display_t * d)
{
#ifndef SETTINGS_TEST
    struct timespec ts;
    if(clock_gettime(CLOCK_BOOTTIME, &ts) == 0) {
        int64_t delta     = (int64_t)ts.tv_sec * G_USEC_PER_SEC + ts.tv_nsec / 1000 - display_time();
        bool resume       = delta > d->suspend_offset + 100000;
        d->suspend_offset = delta;
        if(resume) {
            d->input.last = display_time();
            return true;
        }
    }
#else
    (void)d;
#endif
    return false;
}

static gpointer runtime(gpointer data)
{
    display_t * d = data;
    g_mutex_lock(&d->mutex);
    while(d->running) {
        reconcile(d, resumed(d));
        if(d->heartbeat >= 0) {
            char state = d->input.shielded ? 'D' : 'A';
            if(write(d->heartbeat, &state, 1) < 0 && errno != EAGAIN) {
                d->supervised = false;
                d->heartbeat  = -1;
                d->input.last = display_time();
                reconcile(d, false); /* A dead guard disarms Off immediately. */
            }
        }
        struct pollfd fds[MAX_INPUTS + 3] = {{.fd = d->wake_fd, .events = POLLIN},
                                             {.fd = d->input.changes, .events = POLLIN},
                                             {.fd = d->input.monitor, .events = POLLIN}};
        unsigned count                    = 3;
        for(unsigned i = 0; i < d->input.count; i++)
            fds[count++] = (struct pollfd){.fd = d->input.devices[i].fd, .events = POLLIN};
        int timeout = wait_ms(d);
        g_mutex_unlock(&d->mutex);
        if(poll(fds, count, timeout) > 0 && (fds[0].revents & POLLIN)) {
            eventfd_t value;
            (void)eventfd_read(d->wake_fd, &value);
        }
        g_mutex_lock(&d->mutex);
    }
    g_mutex_unlock(&d->mutex);
    return NULL;
}

void display_start(display_t * d, const store_t * s, int heartbeat, gint * inhibit_queries)
{
    g_atomic_int_set(inhibit_queries, 0);
    *d = (display_t){.inhibit_queries = inhibit_queries,
                     .wake_fd         = -1,
                     .panel.dir       = -1,
                     .input.changes   = -1,
                     .input.monitor   = -1,
                     .input.gate      = -1,
                     .rule            = s->panel,
                     .heartbeat       = heartbeat,
                     .supervised      = heartbeat >= 0};
    g_mutex_init(&d->mutex);
    configure(d, s);
    pgs_display_t * state = &d->snapshot;
    state->valid          = true;
    state->sequence       = 1;
    SET(state->driver, d->rule.kind == PANEL_DCS ? "dcs" : d->rule.kind == PANEL_PWM ? "pwm" : "none");
    SET(state->readback, d->rule.readback == READ_HARDWARE ? "hardware"
                         : d->rule.readback == READ_CACHE  ? "cached"
                                                           : "none");
    SET(state->mode, "Active");
    SET(state->status, "PreferencesOnly");
    SET(state->reason, "UnsupportedPanel");
    if(!d->rule.kind) return;
    state->max_raw         = d->rule.max;
    state->min_visible_raw = d->rule.min;
    d->wake_fd             = eventfd(0, EFD_CLOEXEC | EFD_NONBLOCK);
    if(d->wake_fd < 0) {
        SET(state->reason, "MonitorUnavailable");
        return;
    }
    (void)resumed(d);
    if(d->rule.dim || d->rule.off) activity_init(&d->input);
    reconcile(d, true);
    d->running = true;
    d->thread  = g_thread_new("display", runtime, d);
}

bool display_stop(display_t * d)
{
    g_mutex_lock(&d->mutex);
    d->running = false;
    wake_worker(d);
    g_mutex_unlock(&d->mutex);
    if(d->thread) g_thread_join(d->thread);
    bool restored = true;
    if(d->blank_pending ||
       (d->panel.dir >= 0 && (strcmp(d->snapshot.mode, "Active") || !strcmp(d->snapshot.status, "Failed")))) {
        unsigned normal = d->prefs.revision ? panel_map(d->rule, d->prefs.value[PREF_BRIGHTNESS]) : d->rule.rescue;
        restored        = panel_restore(d->rule, normal);
    }
    activity_close(&d->input);
    panel_close(&d->panel);
    if(d->wake_fd >= 0) close(d->wake_fd);
    g_mutex_clear(&d->mutex);
    return restored;
}

pgs_display_t display_snapshot(display_t * d)
{
    g_mutex_lock(&d->mutex);
    pgs_display_t s = d->snapshot;
    g_mutex_unlock(&d->mutex);
    return s;
}

bool display_prepare(display_t * d, const preferences_t * candidate)
{
    g_mutex_lock(&d->mutex);
    bool ok = true;
    /* A request may race hotplug. Recheck identity, but do not reapply an
     * old level merely because an unrelated preference is being saved. */
    pgs_display_t next = d->snapshot;
    if(next.can_set && d->prefs.revision && strcmp(next.mode, "Off")) {
        int field      = !strcmp(next.mode, "Dimmed") ? PREF_DIM : PREF_BRIGHTNESS;
        unsigned prior = panel_map(d->rule, d->prefs.value[field]);
        unsigned raw   = panel_map(d->rule, candidate->value[field]);
        if(raw != prior && !strcmp(next.status, "Failed")) {
            /* Only the monitor's bounded health probe can re-arm a failed
             * writer. A stream of UI edits must not hammer a broken panel. */
            ok = false;
        } else if(raw != prior) {
            ok = write_target(d, &next, raw);
            if(!ok) {
                char reason[sizeof(next.reason)];
                SET(reason, next.reason);
                bool restored = write_target(d, &next, prior);
                failed(&next, restored ? reason : "RestoreFailed");
            } else
                d->provisional = true;
            publish(d, &next);
        }
    }
    g_mutex_unlock(&d->mutex);
    return ok;
}

void display_finish(display_t * d, const store_t * s, bool success)
{
    g_mutex_lock(&d->mutex);
    bool restore   = d->provisional && !success;
    d->provisional = false;
    configure(d, s);
    if(d->thread) reconcile(d, restore);
    wake_worker(d);
    g_mutex_unlock(&d->mutex);
}
