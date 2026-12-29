/* Historic filename retained for the repository's static-analysis entry.
 * The theme is a settings client only; all device I/O lives in settingsd. */
#include "keyboard_feed.h"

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
#include "keyboard_hidraw.h"
#include <stdlib.h>

static pgs_settings_t * client;
static keyboard_needs_t needs;
static pgs_snapshot_t snapshot;
static bool ready;

bool keyboard_feed_start(keyboard_needs_t requested)
{
    static bool registered;
    if(client || !(requested.keys || requested.battery || requested.indicators)) return true;
    unsigned streams = (requested.keys ? PGS_KBD_KEYS : 0) | ((requested.indicators & KEYBOARD_WPM) ? PGS_KBD_WPM : 0);
    client           = pgs_settings_open_keyboard(streams);
    if(!client) return false;
    needs = requested;
    if(!registered) registered = atexit(keyboard_feed_stop) == 0;
    return true;
}

void keyboard_feed_stop(void)
{
    if(client) pgs_settings_close(client);
    client   = NULL;
    snapshot = (pgs_snapshot_t){0};
    ready    = false;
}

static bool rebound(const pgs_snapshot_t * a, const pgs_snapshot_t * b)
{
    const pgs_keyboard_t *old = &a->keyboard, *next = &b->keyboard;
    return strcmp(a->epoch, b->epoch) || old->generation != next->generation || strcmp(old->port, next->port) ||
           strcmp(old->instance, next->instance) || strcmp(old->link, next->link) ||
           old->has_indicators != next->has_indicators || (old->indicators.known & ~next->indicators.known);
}

void keyboard_feed_take(keyboard_frame_t * frame)
{
    *frame = (keyboard_frame_t){0};
    if(!client) return;
    pgs_keyboard_t previous = snapshot.keyboard;
    bool changed            = false;
    pgs_settings_event_t event;
    while(pgs_settings_poll(client, &event)) {
        changed |= rebound(&snapshot, &event.snapshot);
        snapshot = event.snapshot;
    }
    const pgs_keyboard_t * k = &snapshot.keyboard;
    bool current             = k->valid && !strcmp(k->link, "Ready") && pgs_settings_recent(client);
    frame->reset             = ready && (!current || changed);
    bool initial             = current && (!ready || changed);
    ready                    = current;
    if(!ready) return;
    if(initial) {
        previous = (pgs_keyboard_t){0};
        if(needs.battery) pgs_settings_keyboard_refresh(client, &snapshot, PGS_KBD_BATTERY);
        if(k->has_indicators &&
           (needs.indicators & (KEYBOARD_MACRO | KEYBOARD_LAYER | KEYBOARD_LOCKS | KEYBOARD_OUTPUT)))
            pgs_settings_keyboard_refresh(client, &snapshot, PGS_KBD_INDICATORS);
    }
    keyboard_project(frame, needs, &previous, k);
    if(!k->has_indicators || !(needs.keys || (needs.indicators & KEYBOARD_WPM))) return;
    pgs_keyboard_events_t live;
    pgs_settings_keyboard_take(client, &snapshot, &live);
    frame->reset_live = live.reset;
    if(needs.keys) {
        frame->count = live.count;
        memcpy(frame->keys, live.keys, frame->count);
    }
    if((needs.indicators & KEYBOARD_WPM) && live.has_wpm) {
        frame->updated |= KEYBOARD_WPM;
        frame->wpm = live.wpm;
    }
}
#endif
