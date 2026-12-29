/* No host bus, HID headers or device backend. This is everything a theme
 * needs from the shared library, including legacy and unavailable states. */
#include "keyboard_hidraw.h"
#include <assert.h>

static struct pgs_settings
{
    unsigned mask;
} fake;
static bool open_client, dirty, recent = true;
static unsigned hints[PGS_KBD_SCOPES];
static pgs_keyboard_events_t live;
static pgs_snapshot_t sample = {.epoch    = "first",
                                .keyboard = {.valid        = true,
                                             .generation   = 1,
                                             .link         = "Ready",
                                             .has_protocol = true,
                                             .protocol     = 1,
                                             .sample       = "Fresh",
                                             .has_level    = true,
                                             .level        = 61,
                                             .charge       = PGS_CHARGE_IDLE}};

pgs_settings_t * pgs_settings_open_keyboard(unsigned mask)
{
    assert(!open_client);
    open_client = dirty = true;
    fake.mask           = mask;
    return &fake;
}

void pgs_settings_close(pgs_settings_t * client)
{
    assert(client == &fake && open_client);
    open_client = false;
    live        = (pgs_keyboard_events_t){0};
}

void pgs_settings_refresh(pgs_settings_t * client)
{
    assert(client == &fake);
}

bool pgs_settings_recent(pgs_settings_t * client)
{
    assert(client == &fake);
    return recent;
}

bool pgs_settings_poll(pgs_settings_t * client, pgs_settings_event_t * event)
{
    assert(client == &fake);
    if(!dirty) return false;
    *event = (pgs_settings_event_t){.snapshot = sample};
    dirty  = false;
    return true;
}

void pgs_settings_keyboard_refresh(pgs_settings_t * client, const pgs_snapshot_t * base, pgs_keyboard_scope_t scope)
{
    assert(client == &fake && base->keyboard.valid && recent);
    assert(scope == PGS_KBD_BATTERY || (scope == PGS_KBD_INDICATORS && base->keyboard.has_indicators));
    hints[scope]++;
}

void pgs_settings_keyboard_take(pgs_settings_t * client, const pgs_snapshot_t * base, pgs_keyboard_events_t * events)
{
    assert(client == &fake && base->keyboard.has_indicators && recent);
    *events = live;
    live    = (pgs_keyboard_events_t){0};
}

static keyboard_frame_t take(void)
{
    keyboard_frame_t f;
    keyboard_feed_take(&f);
    return f;
}

static void stop(void)
{
    keyboard_feed_stop();
    keyboard_feed_stop();
    keyboard_frame_t f = take();
    assert(!open_client && !f.reset && !f.updated && !f.count);
    memset(hints, 0, sizeof(hints));
}

int main(void)
{
    assert(keyboard_feed_start((keyboard_needs_t){0}) && !open_client);
    stop();
    assert(keyboard_feed_start((keyboard_needs_t){.battery = true}) && !fake.mask);
    keyboard_frame_t f = take();
    assert(f.updated == KEYBOARD_BATTERY && f.level == 61 && hints[PGS_KBD_BATTERY] == 1);
    stop();

    keyboard_needs_t all = {.keys    = true,
                            .battery = true,
                            .indicators =
                                KEYBOARD_MACRO | KEYBOARD_LAYER | KEYBOARD_LOCKS | KEYBOARD_OUTPUT | KEYBOARD_WPM};
    assert(keyboard_feed_start(all) && fake.mask == PGS_KBD_LIVE_MASK);
    /* A legacy service has battery but no status-v1 or private stream. */
    f = take();
    assert(f.updated == KEYBOARD_BATTERY && f.level == 61 && !hints[PGS_KBD_INDICATORS]);
    sample.keyboard.has_indicators = true;
    sample.keyboard.indicators     = (pgs_keyboard_indicators_t){.known   = PGS_KBD_ALL_INDICATORS,
                                                                 .streams = PGS_KBD_LIVE_MASK,
                                                                 .macro   = 2,
                                                                 .slot1   = 1,
                                                                 .layer   = 7,
                                                                 .leds    = 2,
                                                                 .mode    = 1,
                                                                 .target  = 3,
                                                                 .outputs = {1, 2, 3, 4, 5, 6}};
    dirty                          = true;
    live                           = (pgs_keyboard_events_t){.has_wpm = true, .count = 1};
    f                              = take();
    assert(f.reset && f.updated == (all.indicators | KEYBOARD_BATTERY) && f.count == 1 && f.wpm == 0);
    assert(f.layer == 7 && f.macro == 2 && f.slot1 && !f.slot2 && f.caps_lock && !f.num_lock);
    assert(f.mode == 1 && f.target == 3 && !memcmp(f.outputs, sample.keyboard.indicators.outputs, 6));
    dirty = true;
    f     = take();
    assert(!f.updated && !f.count && !f.reset && hints[PGS_KBD_INDICATORS] == 1);
    sample.keyboard.indicators.layer = 1;
    dirty                            = true;
    assert(take().updated == KEYBOARD_LAYER);
    live.reset = true;
    f          = take();
    assert(f.reset_live && !f.reset && !f.updated);
    sample.keyboard.has_level = false;
    strcpy(sample.keyboard.sample, "Stale");
    dirty = true;
    f     = take();
    assert(f.updated == KEYBOARD_BATTERY && !f.charge && !f.level);
    recent = false;
    assert(take().reset && !take().reset);
    recent = true;
    assert(take().updated & KEYBOARD_LAYER);
    sample.keyboard.generation++;
    dirty = true;
    assert(take().reset);
    strcpy(sample.epoch, "next");
    dirty = true;
    assert(take().reset && hints[PGS_KBD_INDICATORS] == 4);
    stop();

    assert(keyboard_feed_start((keyboard_needs_t){.keys = true, .battery = true}) && fake.mask == PGS_KBD_KEYS);
    live.count = 1;
    f          = take();
    assert(f.count == 1 && !f.updated && !hints[PGS_KBD_INDICATORS]);
    stop();

    assert(keyboard_feed_start((keyboard_needs_t){.indicators = KEYBOARD_LAYER}) && !fake.mask);
    assert(take().updated == KEYBOARD_LAYER && !hints[PGS_KBD_BATTERY]);
    stop();
    assert(keyboard_feed_start((keyboard_needs_t){.indicators = KEYBOARD_WPM}) && fake.mask == PGS_KBD_WPM);
    live = (pgs_keyboard_events_t){.has_wpm = true, .wpm = 77};
    f    = take();
    assert(f.updated == KEYBOARD_WPM && f.wpm == 77 && !hints[PGS_KBD_INDICATORS]);
    stop();
    return 0;
}
