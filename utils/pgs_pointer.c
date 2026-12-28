/* Optional local pointer for a 536 x 240 logical display. The physical
 * libinput devices keep their own focus, cursor and button state. */
#ifndef _GNU_SOURCE
#define _GNU_SOURCE
#endif
#include "pgs_pointer.h"

#if !defined(PC_SIM) || !PC_SIM
#include "lvgl/lvgl.h"
#include "pgs_input.h"
#include <errno.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/un.h>
#include <unistd.h>

static int listener = -1;
static int client   = -1;
static lv_indev_t * pointer;
static bool held;
static int x, y;
static uint32_t last;

static void cancel(void)
{
    if(held) lv_indev_reset(pointer, NULL); /* no release click after connection loss */
    held = false;
}

static void disconnect_client(void)
{
    cancel();
    if(client >= 0) close(client);
    client = -1;
}

static void accept_client(void)
{
    int fd = accept4(listener, NULL, NULL, SOCK_CLOEXEC | SOCK_NONBLOCK);
    if(fd < 0) return;
    struct ucred cred;
    socklen_t len = sizeof(cred);
    if(getsockopt(fd, SOL_SOCKET, SO_PEERCRED, &cred, &len) || len != sizeof(cred) || cred.uid != 0 ||
       send(fd, "P1", 2, MSG_NOSIGNAL) != 2) {
        close(fd);
        return;
    }
    client = fd;
}

static void poll_pointer(void)
{
    if(client < 0) {
        accept_client();
        return;
    }
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    uint64_t us  = (uint64_t)ts.tv_sec * 1000000 + ts.tv_nsec / 1000;
    uint32_t now = (uint32_t)(us / 1000);
    if(held && (now - last > 350 || pgs_input_blocked(us))) cancel();

    /* A single datagram per read ensures that even a fast tap has a
     * distinct down and up. Drop queued events from before a wake-up. */
    uint8_t packet[9];
    ssize_t n = recv(client, packet, sizeof(packet), MSG_TRUNC);
    if(n < 0 && (errno == EAGAIN || errno == EINTR)) return;
    if(n != sizeof(packet)) {
        disconnect_client();
        return;
    }
    uint32_t sent;
    memcpy(&sent, packet + 5, sizeof(sent)); /* RK3506 little-endian */
    uint32_t age = now - sent;
    int px       = packet[1] | (packet[2] << 8);
    int py       = packet[3] | (packet[4] << 8);
    if(age > 250 || px >= 536 || py >= 240 || pgs_input_blocked(us - age * 1000)) {
        cancel();
        return;
    }
    switch(packet[0]) {
        case 'D':
            if(held) cancel();
            held = true;
            break;
        case 'M':
        case 'H':
            if(!held) return;
            break;
        case 'U':
            if(!held) return;
            held = false;
            break;
        default: cancel(); return;
    }
    x    = px;
    y    = py;
    last = sent;
}

static void read_pointer(lv_indev_t * indev, lv_indev_data_t * data)
{
    (void)indev;
    poll_pointer();
    /* LVGL rotates the raw point by 270 degrees in indev_pointer_proc. */
    data->point.x = 239 - y;
    data->point.y = x;
    data->state   = held ? LV_INDEV_STATE_PRESSED : LV_INDEV_STATE_RELEASED;
}

void pgs_pointer_close(void)
{
    disconnect_client();
    if(listener >= 0) close(listener);
    listener = -1;
    if(pointer) lv_indev_delete(pointer);
    pointer = NULL;
}

void pgs_pointer_open(void)
{
    if(listener >= 0 || !lv_display_get_default()) return;
    const struct sockaddr_un address = {.sun_family = AF_UNIX, .sun_path = "\0pgs.pointer.v1"};
    listener                         = socket(AF_UNIX, SOCK_SEQPACKET | SOCK_CLOEXEC | SOCK_NONBLOCK, 0);
    if(listener < 0) return;
    if(bind(listener, (const struct sockaddr *)&address,
            offsetof(struct sockaddr_un, sun_path) + sizeof("\0pgs.pointer.v1") - 1) ||
       listen(listener, 1)) {
        pgs_pointer_close();
        return;
    }
    pointer = lv_indev_create();
    if(!pointer) {
        pgs_pointer_close();
        return;
    }
    lv_indev_set_type(pointer, LV_INDEV_TYPE_POINTER);
    lv_indev_set_read_cb(pointer, read_pointer);
    lv_timer_set_period(lv_indev_get_read_timer(pointer), 16);
}
#endif
