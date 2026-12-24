/* Optional board acceptance probe, not installed in the firmware. Mutations
 * require the exact epoch and revision reviewed in a previous read. */
#include "pgs_settings.h"

#include <inttypes.h>
#include <stdio.h>
#include <string.h>
#include <unistd.h>

static bool receive(pgs_settings_t * client, unsigned job, pgs_snapshot_t * snapshot)
{
    pgs_settings_event_t event;
    for(int i = 0; i < 1000; i++) {
        if(!pgs_settings_poll(client, &event)) {
            usleep(10000);
            continue;
        }
        if(job != event.job) continue;
        if(event.result != PGS_SETTINGS_OK) {
            fprintf(stderr, "settings result: %d\n", event.result);
            return false;
        }
        *snapshot = event.snapshot;
        printf("%s %" PRIu32 " %s %s reason=%s", snapshot->epoch, snapshot->prefs.revision, snapshot->state,
               snapshot->source, *snapshot->reason ? snapshot->reason : "-");
        if(snapshot->has_values)
            printf(" brightness=%" PRIu32 " dim=%" PRIu32, snapshot->prefs.value[PREF_BRIGHTNESS],
                   snapshot->prefs.value[PREF_DIM]);
        printf(" writable=%x reset=%d\n", snapshot->writable, snapshot->can_reset);
        const pgs_display_t * d = &snapshot->display;
        if(d->valid) {
            printf("display seq=%" PRIu64 " %s %s %s readback=%s reason=%s set=%d dim=%d off=%d", d->sequence,
                   d->driver, d->mode, d->status, d->readback, d->reason, d->can_set, d->can_dim, d->can_off);
            if(d->has_request) printf(" target=%u", d->requested_raw);
            if(d->has_observation) printf(" observed=%u", d->observed_raw);
            putchar('\n');
        }
        const pgs_keyboard_t * k = &snapshot->keyboard;
        if(k->valid) {
            printf("keyboard seq=%" PRIu64 " generation=%" PRIu64 " %s %s charge=%s reason=%s", k->sequence,
                   k->generation, k->link, k->sample,
                   k->charge == PGS_CHARGE_ACTIVE ? "Charging"
                   : k->charge == PGS_CHARGE_IDLE ? "Idle"
                                                  : "Unknown",
                   *k->reason ? k->reason : "-");
            if(k->has_protocol) printf(" protocol=%04x", k->protocol);
            if(k->has_level) printf(" level=%u", k->level);
            putchar('\n');
        }
        fflush(stdout);
        return true;
    }
    fprintf(stderr, "No event within 10 seconds\n");
    return false;
}

int main(int argc, char ** argv)
{
    bool watch  = argc == 2 && !strcmp(argv[1], "watch");
    bool reset  = argc == 4 && !strcmp(argv[1], "reset");
    bool levels = argc == 4 && !strcmp(argv[1], "set-50");
    if(argc != 1 && !watch && !reset && !levels) {
        fprintf(stderr, "Usage: %s [watch | set-50 EPOCH REVISION | reset EPOCH REVISION]\n", argv[0]);
        return 2;
    }
    pgs_settings_t * client = pgs_settings_open();
    pgs_snapshot_t s;
    bool ok = receive(client, 0, &s);
    if(ok && watch) ok = receive(client, 0, &s);
    if(ok && (reset || levels)) {
        char revision[16];
        snprintf(revision, sizeof(revision), "%" PRIu32, s.prefs.revision);
        ok = !strcmp(s.epoch, argv[2]) && !strcmp(revision, argv[3]);
        if(ok) {
            preferences_t p          = s.prefs;
            p.value[PREF_BRIGHTNESS] = 50;
            p.value[PREF_DIM]        = 15;
            unsigned job = reset ? pgs_settings_reset(client, &s) : pgs_settings_apply(client, &s, &p, PREF_LEVELS);
            ok           = job && receive(client, job, &s);
        }
    }
    pgs_settings_close(client);
    return ok ? 0 : 1;
}
