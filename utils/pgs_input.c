#include "pgs_input.h"
#include "pgs_wake.h"
#include <fcntl.h>
#include <errno.h>
#include <stdlib.h>
#include <time.h>
#include <unistd.h>
#include <sys/ioctl.h>

static int gate              = -1;
static const char * keyboard = "/dev/input/event3";
static const char * mouse    = "/dev/input/event4";

void pgs_input_init(void)
{
    if(gate < 0) gate = pgs_wake_open();
    /* Keep the stable UART links even while they briefly disappear. A
     * newly connected USB device can take the old event numbers. */
    const char * kbd = "/dev/input/by-path/platform-ff0d0000.serial-event-kbd";
    const char * ptr = "/dev/input/by-path/platform-ff0d0000.serial-event-mouse";
    if(!access(kbd, F_OK)) keyboard = kbd;
    if(!access(ptr, F_OK)) mouse = ptr;
}

void pgs_input_foreground(bool active)
{
    /* A failed claim is safe: without a participating foreground the
     * service must not turn the screen off. */
    if(gate >= 0) pgs_wake_foreground(gate, active);
}

bool pgs_input_blocked(uint64_t timestamp_us)
{
    return gate < 0 || pgs_wake_blocked(gate, timestamp_us);
}

const char * pgs_input_keyboard_path(void)
{
    const char * path = getenv("PGS_KEYBOARD");
    return path && *path ? path : keyboard;
}

const char * pgs_input_mouse_path(void)
{
    const char * path = getenv("PGS_MOUSE");
    return path && *path ? path : mouse;
}

static int open_keyboard(void)
{
#if defined(PC_SIM) && PC_SIM
    return -1;
#else
    int fd    = open(pgs_input_keyboard_path(), O_RDONLY | O_NONBLOCK | O_CLOEXEC);
    int clock = CLOCK_MONOTONIC;
    if(fd >= 0 && ioctl(fd, EVIOCSCLOCKID, &clock) < 0) {
        close(fd);
        return -1;
    }
    return fd;
#endif
}

int pgs_input_next_key(pgs_input_reader_t * reader, struct input_event * ev)
{
    if(reader->fd < 0) {
        struct timespec now;
        if(clock_gettime(CLOCK_MONOTONIC, &now) || now.tv_sec < reader->retry) return 0;
        reader->retry = now.tv_sec + 1;
        reader->fd    = open_keyboard();
        if(reader->fd < 0) return 0;
    }
    for(int i = 0; i < 64; i++) {
        ssize_t n = read(reader->fd, ev, sizeof(*ev));
        if(n < 0 && (errno == EINTR || errno == EAGAIN)) return 0;
        if(n != sizeof(*ev) || (ev->type == EV_SYN && ev->code == SYN_DROPPED)) {
            close(reader->fd);
            reader->fd = -1;
            return -1; /* discard stale held keys; never replay a partial frame */
        }
        if(ev->type == EV_KEY &&
           !pgs_wake_blocked(gate, (uint64_t)ev->input_event_sec * 1000000 + ev->input_event_usec))
            return 1;
    }
    return 0;
}

#if !defined(PC_SIM) || !PC_SIM
#include <libinput.h>

/* Filter at dequeue, BEFORE LVGL synthesizes an Enter release or puts
 * pointer presses in its own ring. Only wrap this core's libinput calls,
 * not the system library, other processes or the upstream LVGL checkout. */
struct libinput_event * __real_libinput_get_event(struct libinput * context);
struct libinput_event * __wrap_libinput_get_event(struct libinput * context)
{
    struct libinput_event * event;
    while((event = __real_libinput_get_event(context))) {
        uint64_t timestamp;
        switch(libinput_event_get_type(event)) {
            case LIBINPUT_EVENT_KEYBOARD_KEY:
                timestamp = libinput_event_keyboard_get_time_usec(libinput_event_get_keyboard_event(event));
                break;
            case LIBINPUT_EVENT_POINTER_BUTTON:
            case LIBINPUT_EVENT_POINTER_MOTION:
            case LIBINPUT_EVENT_POINTER_MOTION_ABSOLUTE:
            case LIBINPUT_EVENT_POINTER_AXIS:
                timestamp = libinput_event_pointer_get_time_usec(libinput_event_get_pointer_event(event));
                break;
            default: return event;
        }
        if(!pgs_wake_blocked(gate, timestamp)) return event;
        libinput_event_destroy(event);
    }
    return NULL;
}
#endif
