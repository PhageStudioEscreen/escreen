#pragma once

#include "pgs_preferences.h"
#include "pgs_display.h"
#include "pgs_keyboard.h"

/* Owned, trivially copyable snapshots/events. All I/O runs on a private
 * worker; a UI may poll from a thread with no GLib event loop. */
typedef struct pgs_settings pgs_settings_t;
typedef struct
{
    char epoch[64];
    preferences_t prefs;
    pgs_display_t display;
    pgs_keyboard_t keyboard;
    char state[24], source[16], reason[64];
    unsigned writable;
    bool can_reset, internal, has_values, policy_valid;
    unsigned excluded_count;
    struct
    {
        char card[64];
        int device;
    } excluded[8];
} pgs_snapshot_t;

typedef enum {
    PGS_SETTINGS_OK,
    PGS_SETTINGS_OFFLINE,
    PGS_SETTINGS_DENIED,
    PGS_SETTINGS_READ_ONLY,
    PGS_SETTINGS_INVALID,
    PGS_SETTINGS_CONFLICT,
    PGS_SETTINGS_WRITE_FAILED,
    PGS_SETTINGS_UNCERTAIN,
    PGS_SETTINGS_INCOMPATIBLE,
    PGS_SETTINGS_HARDWARE_FAILED
} pgs_settings_result_t;

typedef struct
{
    pgs_snapshot_t snapshot;
    pgs_settings_result_t result;
    unsigned job; /* zero for an unsolicited refresh; never a write acknowledgement */
    uint32_t revision;
} pgs_settings_event_t;

pgs_settings_t * pgs_settings_open(void);
/* Opt in only for the foreground keyboard theme. The ordinary client never
 * opens a private channel. Live data is separate from public status events. */
pgs_settings_t * pgs_settings_open_keyboard(unsigned streams);
void pgs_settings_keyboard_take(pgs_settings_t * client, const pgs_snapshot_t * base, pgs_keyboard_events_t * events);
void pgs_settings_refresh(pgs_settings_t * client);
bool pgs_settings_poll(pgs_settings_t * client, pgs_settings_event_t * event);
/* One outstanding job. Submit against the snapshot the user edited/confirmed.
 * Acknowledgements include a fresh snapshot, possibly newer than revision. */
unsigned pgs_settings_apply(pgs_settings_t * client, const pgs_snapshot_t * base, const preferences_t * values,
                            unsigned fields);
unsigned pgs_settings_reset(pgs_settings_t * client, const pgs_snapshot_t * base);
void pgs_settings_close(pgs_settings_t * client);
bool pgs_settings_recent(pgs_settings_t * client);
/* Coalesced refresh hint, not a preference transaction. Only the latest
 * snapshot of the same device/owner can authorize it. */
void pgs_settings_keyboard_refresh(pgs_settings_t * client, const pgs_snapshot_t * base, pgs_keyboard_scope_t scope);
