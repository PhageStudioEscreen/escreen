#pragma once

#include <stdbool.h>
#include <stdint.h>

/* Stable device slots, not scan order. A central may have several links. */
enum { BT_CAPACITY = 32, BT_NAME_MAX = 24, BT_MAX_STEPS = 4 };
enum { BT_SYSTEM_AUDIO = -1 };
typedef enum {
    BT_KEYBOARD,
    BT_MOUSE,
    BT_HEADPHONES,
    BT_SPEAKER,
    BT_GAMEPAD,
    BT_WATCH,
    BT_SENSOR,
    BT_BEACON,
    BT_OTHER,
    BT_HID,
    BT_PHONE,
    BT_LAPTOP,
    BT_PRINTER,
    BT_REMOTE,
    BT_TABLET,
    BT_MICROPHONE,
    BT_TV,
    BT_HEADSET,
    BT_CAMERA,
    BT_TRACKER,
    BT_TYPE_COUNT
} bt_type_t;
typedef enum { BT_JUST_WORKS, BT_PASSKEY, BT_COMPARE, BT_BROADCAST_ONLY } bt_pairing_t;
typedef struct
{
    const char *name, *address, *transport;
    bt_type_t type;
    bt_pairing_t pairing;
    int rssi, battery; /* battery < 0: not reported */
    bool visible, paired, connected;
    bool has_microphone; /* Capture service confirmed, not inferred from playback. */
} bt_device_t;

typedef enum { BT_IDLE, BT_SCANNING, BT_PAIR, BT_CONNECT, BT_DISCONNECT, BT_FORGET, BT_DISABLE } bt_operation_t;
typedef enum { BT_LINK, BT_AUTH, BT_BOND, BT_SERVICES, BT_DROP, BT_REMOVE } bt_step_t;
typedef struct
{
    bt_operation_t op;
    int id;
    bt_step_t steps[BT_MAX_STEPS];
    unsigned count, step;
    uint32_t elapsed_ms, duration_ms, code;
    bool waiting, failed;
} bt_flow_t;

typedef struct
{
    char name[BT_NAME_MAX + 1];
    bool enabled, discoverable, simulated;
    bt_device_t devices[BT_CAPACITY];
    int count;
    int audio_output; /* Single device slot, or BT_SYSTEM_AUDIO. */
    unsigned scan_generation;
    bt_flow_t flow;
} bt_snapshot_t;

static inline bool bt_valid_id(const bt_snapshot_t * s, int id)
{
    return id >= 0 && id < s->count && id < BT_CAPACITY;
}

static inline bool bt_is_audio(const bt_device_t * d)
{
    return d->type == BT_HEADPHONES || d->type == BT_HEADSET || d->type == BT_SPEAKER;
}

static inline bool bt_can_play(const bt_snapshot_t * s, int id)
{
    return s->enabled && bt_valid_id(s, id) && s->devices[id].connected && bt_is_audio(&s->devices[id]);
}

static inline bool bt_can_capture(const bt_snapshot_t * s, int id)
{
    return s->enabled && bt_valid_id(s, id) && s->devices[id].connected && s->devices[id].has_microphone;
}

typedef struct
{
    void (*init)(bt_snapshot_t *);
    void (*power)(bt_snapshot_t *, bool);
    void (*discoverable)(bt_snapshot_t *, bool);
    bool (*rename)(bt_snapshot_t *, const char *);
    void (*set_audio_output)(bt_snapshot_t *, int id);
    void (*start)(bt_snapshot_t *, bt_operation_t, int id);
    void (*confirm)(bt_snapshot_t *);
    void (*cancel)(bt_snapshot_t *);
    /* Return true only for a visible change. Never wait for a remote device. */
    bool (*poll)(bt_snapshot_t *, uint32_t elapsed_ms);
} bt_backend_t;
