/* 536 x 240 foreground preview. Only the LVGL thread touches the display.
 * An authenticated local reader pulls JPEGs; USB/backpressure never queues
 * work on the UI thread. No socket files, image files or network listeners. */
#ifndef _GNU_SOURCE
#define _GNU_SOURCE
#endif
#include "pgs_preview.h"
#include "lvgl/lvgl.h"
#include <pthread.h>
#include <setjmp.h>
#include <stdatomic.h>
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/time.h>
#include <sys/un.h>
#include <unistd.h>
#include <jpeglib.h>

enum { WIDTH = 536, HEIGHT = 240, STRIDE = WIDTH * 4, FRAME_BYTES = STRIDE * HEIGHT };

typedef struct {
    int fd;
    pthread_t thread;
    atomic_bool finished;
    pthread_mutex_t lock;
    bool updated;
    unsigned char * latest;
    unsigned char frames[2][FRAME_BYTES];
} subscriber_t;

static int listener = -1;
static subscriber_t * viewer;
static lv_timer_t * monitor;

typedef struct {
    struct jpeg_error_mgr error;
    jmp_buf fail;
    struct jpeg_compress_struct codec;
    unsigned char * bytes;
    unsigned long length;
} encoder_t;

static void codec_error(j_common_ptr jpeg)
{
    encoder_t * enc = (encoder_t *)jpeg->err;
    longjmp(enc->fail, 1);
}

static bool send_all(int fd, const void * bytes, size_t size)
{
    const unsigned char * p = bytes;
    while(size) {
        ssize_t sent = send(fd, p, size, MSG_NOSIGNAL);
        if(sent <= 0) return false;
        p += sent;
        size -= sent;
    }
    return true;
}

/* A one-byte quality request gets a little-endian uint32 length and a
 * baseline JPEG. Zero means no new pixels; a new quality forces re-encoding
 * even if the application has not invalidated its screen since last time. */
static bool reply(int fd, unsigned char * pixels, int quality)
{
    /* libjpeg's default fatal handler exits the process. A bad frame or
     * allocation failure must only disconnect this preview. */
    encoder_t * enc = calloc(1, sizeof(*enc));
    if(!enc) return false;
    struct jpeg_compress_struct * c = &enc->codec;
    c->err = jpeg_std_error(&enc->error);
    enc->error.error_exit = codec_error;
    bool ok = false;
    if(setjmp(enc->fail) == 0) {
        jpeg_create_compress(c);
        jpeg_mem_dest(c, &enc->bytes, &enc->length);
        c->image_width      = WIDTH;
        c->image_height     = HEIGHT;
        c->input_components = 4;
        c->in_color_space   = JCS_EXT_BGRX;
        jpeg_set_defaults(c);
        /* Keep the same resolution and 4:4:4 sampling for small colored text
         * on every preset. 'Original' is still lossy JPEG, not raw pixels. */
        c->comp_info[0].h_samp_factor = 1;
        c->comp_info[0].v_samp_factor = 1;
        jpeg_set_quality(c, quality, TRUE);
        jpeg_start_compress(c, TRUE);
        while(c->next_scanline < HEIGHT) {
            JSAMPROW row = pixels + c->next_scanline * STRIDE;
            jpeg_write_scanlines(c, &row, 1);
        }
        jpeg_finish_compress(c);
        uint32_t length = enc->length;
        ok = length && length <= FRAME_BYTES && send_all(fd, &length, sizeof(length)) &&
             send_all(fd, enc->bytes, length);
    }
    jpeg_destroy_compress(c);
    free(enc->bytes);
    free(enc);
    return ok;
}

static void * serve(void * opaque)
{
    subscriber_t * s = opaque;
    unsigned char * current = s->frames[1];
    unsigned char quality, last = 0;
    while(recv(s->fd, &quality, 1, 0) == 1) {
        if(quality != 95 && quality != 85 && quality != 65) break;
        /* Only swap ownership here. The producer can overwrite a pending
         * frame while the encoder or the reader is slow. */
        pthread_mutex_lock(&s->lock);
        bool fresh = s->updated;
        if(fresh) {
            unsigned char * spare = current;
            current = s->latest;
            s->latest = spare;
            s->updated = false;
        }
        pthread_mutex_unlock(&s->lock);

        if(!fresh && (!last || quality == last)) {
            const uint32_t empty = 0;
            if(!send_all(s->fd, &empty, sizeof(empty))) break;
            continue;
        }
        if(!reply(s->fd, current, quality)) break;
        last = quality;
    }
    shutdown(s->fd, SHUT_RDWR);
    atomic_store(&s->finished, true);
    return NULL;
}

static void disconnect(void)
{
    if(!viewer) return;
    shutdown(viewer->fd, SHUT_RDWR);
    pthread_join(viewer->thread, NULL);
    close(viewer->fd);
    pthread_mutex_destroy(&viewer->lock);
    free(viewer);
    viewer = NULL;
}

static int open_listener(void)
{
#ifdef PGS_PREVIEW_TEST
    /* Linux autobind: tests must not collide with another display. */
    static const char name[] = "";
#else
    static const char name[] = "\0pgs.preview.v1";
#endif
    struct sockaddr_un address = {.sun_family = AF_UNIX};
    memcpy(address.sun_path, name, sizeof(name) - 1);
    int fd = socket(AF_UNIX, SOCK_STREAM | SOCK_NONBLOCK | SOCK_CLOEXEC, 0);
    if(fd < 0) return -1;
    if(bind(fd, (struct sockaddr *)&address, offsetof(struct sockaddr_un, sun_path) + sizeof(name) - 1) ||
       listen(fd, 1)) {
        close(fd);
        return -1;
    }
    return fd;
}

static void poll_viewer(lv_timer_t * timer)
{
    if(viewer && atomic_load(&viewer->finished)) disconnect();
    if(viewer) return;
    /* A departing app may still own the abstract name on the first tick. */
    if(listener < 0) listener = open_listener();
    if(listener < 0) return;
    int fd = accept4(listener, NULL, NULL, SOCK_CLOEXEC);
    if(fd < 0) return;
    struct ucred peer;
    socklen_t length = sizeof(peer);
    struct timeval timeout = {.tv_sec = 5};
    if(getsockopt(fd, SOL_SOCKET, SO_PEERCRED, &peer, &length) || peer.uid != geteuid() ||
       setsockopt(fd, SOL_SOCKET, SO_RCVTIMEO, &timeout, sizeof(timeout)) ||
       setsockopt(fd, SOL_SOCKET, SO_SNDTIMEO, &timeout, sizeof(timeout))) {
        close(fd);
        return;
    }
    subscriber_t * s = malloc(sizeof(*s));
    if(!s || pthread_mutex_init(&s->lock, NULL)) {
        free(s);
        close(fd);
        return;
    }
    s->fd      = fd;
    s->latest  = s->frames[0];
    s->updated = false;
    atomic_init(&s->finished, false);
    if(pthread_create(&s->thread, NULL, serve, s)) {
        pthread_mutex_destroy(&s->lock);
        free(s);
        close(fd);
        return;
    }
    viewer = s;
    /* A static page may not have another natural refresh for minutes. */
    lv_obj_invalidate(lv_display_get_screen_active(lv_timer_get_user_data(timer)));
}

static void snapshot(lv_event_t * event)
{
    if(!viewer) return;
    lv_display_t * display = lv_event_get_target(event);
    lv_draw_buf_t * buf = lv_display_get_buf_active(display);
    if(!lv_display_flush_is_last(display) || !buf || buf->header.cf != LV_COLOR_FORMAT_XRGB8888 ||
       buf->header.w != WIDTH || buf->header.h != HEIGHT || buf->header.stride != STRIDE ||
       buf->data_size < FRAME_BYTES) return;
    /* FLUSH_START precedes the driver's 270-degree rotation and buffer swap.
     * The worker never retains a pointer into LVGL. */
    pthread_mutex_lock(&viewer->lock);
    memcpy(viewer->latest, buf->data, FRAME_BYTES);
    viewer->updated = true;
    pthread_mutex_unlock(&viewer->lock);
}

static void close_preview(lv_event_t * event)
{
    (void)event;
    if(listener >= 0) close(listener);
    listener = -1;
    lv_timer_delete(monitor);
    monitor = NULL;
    disconnect();
}

void pgs_preview_open(void)
{
#ifndef PGS_PREVIEW_TEST
    if(geteuid() != 0) return;
#endif
    lv_display_t * display = lv_display_get_default();
    if(!display || monitor || lv_display_get_horizontal_resolution(display) != WIDTH ||
       lv_display_get_vertical_resolution(display) != HEIGHT ||
       lv_display_get_color_format(display) != LV_COLOR_FORMAT_XRGB8888) return;
    monitor = lv_timer_create(poll_viewer, 25, display);
    if(!monitor) return;
    listener = open_listener();
    lv_display_add_event_cb(display, snapshot, LV_EVENT_FLUSH_START, NULL);
    lv_display_add_event_cb(display, close_preview, LV_EVENT_DELETE, NULL);
}
