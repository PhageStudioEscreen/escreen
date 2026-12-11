#include "pgs_modules.h"

#include <stdio.h>
#include <signal.h>
#include <pthread.h>
#include <dbus/dbus.h>
#include "pgs_dbus_dispatch.h"

/*
 * Front/background state machine (race-free):
 *
 * The previous implementation reused an unowned pthread_mutex as an event
 * signal: the dbus thread took the lock on 'States(0)' ('suspend') and the
 * main thread 'waited' and immediately unlocked it. This raced whenever both
 * threads locked the same mutex around the same moment -- a later unlock
 * could release a lock HELD by the other thread, permanently corrupting the
 * mutex (stuck suspend / broken resume).
 *
 * It is replaced here by an explicit state guarded by state_mutex together
 * with state_cond for signaling:
 *
 *   - all state transitions ('States' messages) are serialized under
 *     state_mutex and broadcast on state_cond, so a main thread that is
 *     about to wait can never miss a transition and cannot corrupt the lock;
 *   - pgs_wait_become_foreground() condition-waits until the state is
 *     foreground, which is immune to spurious wakeups and lost signals;
 *   - the 'suspend' case only latches the state, no lock/unlock pair is
 *     ever handed between threads.
 */

/* File-local: only this translation unit touches the state machine (the
 * header exposes no access to these). */
static pthread_mutex_t state_mutex = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t state_cond   = PTHREAD_COND_INITIALIZER;
static int state                   = PGS_LVGL_FOREGROUND;

int pgs_get_lvgl_foreground(void)
{
    int value;

    pthread_mutex_lock(&state_mutex);
    value = state;
    pthread_mutex_unlock(&state_mutex);

    return value;
}

void pgs_wait_become_foreground(void)
{
    pthread_mutex_lock(&state_mutex);
    while(state == PGS_LVGL_BACKGROUND) {
        pthread_cond_wait(&state_cond, &state_mutex);
    }
    pthread_mutex_unlock(&state_mutex);
}

void pgs_dispatch_dbus_message(int data)
{
    pthread_mutex_lock(&state_mutex);

    if(PGS_LVGL_FOREGROUND == data) {
        /* resume: wake up whoever is waiting */
        state = PGS_LVGL_FOREGROUND;
        pthread_cond_broadcast(&state_cond);
    } else if(PGS_LVGL_BACKGROUND == data) {
        /* suspend: latch the background state */
        state = PGS_LVGL_BACKGROUND;
    } else {
        /* unknown state, ignore */
    }

    pthread_mutex_unlock(&state_mutex);
}
