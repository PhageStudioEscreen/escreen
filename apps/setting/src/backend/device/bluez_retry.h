#pragma once

#include "backend/device/bluez.h"

/* All policy state is private to the existing BlueZ worker. */
typedef struct bluez_policy bluez_policy_t;
bluez_policy_t * bluez_policy_open(void);
void bluez_policy_close(bluez_policy_t * policy);
const char * bluez_policy_set(bluez_policy_t * policy, const bluez_peer_t * peer, bool enable);
void bluez_policy_manual(bluez_policy_t * policy, const bluez_peer_t * peer, bool paused);
void bluez_policy_update(bluez_policy_t * policy, bluez_t * b, GDBusProxy * adapter, bluez_report_t * report,
                         GAsyncQueue * queue, gint * suspended);
