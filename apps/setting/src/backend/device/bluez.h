#pragma once

#include "backend/device/bluetooth.h"
#include <gio/gio.h>

#define BLUEZ_ADAPTER "org.bluez.Adapter1"
#define BLUEZ_DEVICE "org.bluez.Device1"

typedef struct
{
    uint64_t token;
    char name[129], address[18];
    bt_type_t type;
    int rssi, battery;
    bool connected, paired, visible, named, blocked, known_link, known_pair, known_block;
    bt_retry_t retry;
    char key[65];
    const char * transport;
} bluez_peer_t;

typedef struct
{
    bt_status_t status;
    uint64_t binding;
    char name[129], address[18];
    bool enabled, discoverable, truncated, scanning, background, background_unavailable;
    unsigned timeout, completed;
    bluez_peer_t peers[BT_CAPACITY];
} bluez_report_t;

/* All D-Bus objects stay on the worker's thread-default context. */
typedef struct
{
    GDBusConnection * bus;
    GDBusObjectManager * manager;
    GDBusProxy * discovery;
    GCancellable * quit;
    gint64 deadline;
    uint64_t serial, retain;
    unsigned sweep, completed, challenge;
    /* Worker-owned scratch space, never copied to the UI or stacked inside
     * the dispatch loop and its nested property checks. */
    bluez_report_t scratch;
    bluez_peer_t selected[BT_CAPACITY];
} bluez_t;

GDBusProxy * bluez_target(bluez_t * bluez, uint64_t binding, uint64_t token);
bool bluez_matches(GDBusProxy * device, uint64_t token);

typedef struct
{
    gint cancel, answer;
    void (*publish)(void * context, const bt_flow_t * flow);
    void * context;
} bluez_control_t;

const char * bluez_operate(bluez_t * bluez, GDBusProxy * adapter, uint64_t binding, uint64_t token, bt_operation_t op,
                           int slot, bluez_control_t * control);
GDBusProxy * bluez_adapter(bluez_t * bluez, bluez_report_t * report);
void bluez_devices(bluez_t * bluez, GDBusProxy * adapter, const bluez_report_t * previous, bluez_report_t * report);

#define BLUEZ_AUDIO_SOURCE "0000110a-0000-1000-8000-00805f9b34fb"
#define BLUEZ_AUDIO_SINK "0000110b-0000-1000-8000-00805f9b34fb"

typedef struct
{
    bool connect_type, disconnect_type, cancel_type, connect_profile;
} bluez_api_t;

bool bluez_device_api(bluez_t * b, const char * owner, const char * path, bluez_api_t * api);
const char * bluez_input_status(const char * adapter, const bluez_peer_t * peer);
bool bluez_source_ready(GDBusProxy * adapter);
bool bluez_audio_sink(GDBusProxy * device);
GVariant * bluez_connect_args(const bluez_api_t * api, GDBusProxy * device);
bool bluez_ensure_source(bluez_t * b, GDBusProxy * adapter, bluez_control_t * control);
const char * bluez_audio_transport(bluez_t * b, const char * path);
