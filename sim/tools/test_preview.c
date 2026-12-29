/* Use the real producer and encoder, but an offscreen display and a
 * private autobound Linux socket. Never take the board's socket name. */
#define PGS_PREVIEW_TEST 1
#include "pgs_preview.c"
#include <assert.h>

static uint32_t buffers[2][WIDTH * HEIGHT];
static uint8_t wire[FRAME_BYTES];
static uint8_t rgb[HEIGHT][WIDTH * 3];

static void flush(lv_display_t * d, const lv_area_t * area, uint8_t * data)
{
    (void)area;
    (void)data;
    lv_display_flush_ready(d);
}

static int subscribe(void)
{
    struct sockaddr_un address;
    socklen_t len = sizeof(address);
    assert(getsockname(listener, (struct sockaddr *)&address, &len) == 0);
    int client = socket(AF_UNIX, SOCK_STREAM, 0);
    assert(client >= 0 && connect(client, (struct sockaddr *)&address, len) == 0);
    poll_viewer(monitor);
    assert(viewer != NULL);
    return client;
}

static int fetch(int fd, uint8_t quality, bool changed)
{
    uint32_t size;
    assert(send(fd, &quality, 1, MSG_NOSIGNAL) == 1);
    assert(recv(fd, &size, 4, MSG_WAITALL) == 4);
    if(!changed) {
        assert(!size);
        return 0;
    }
    assert(size && size <= sizeof(wire));
    assert(recv(fd, wire, size, MSG_WAITALL) == size);
    struct jpeg_decompress_struct j = {0};
    struct jpeg_error_mgr err;
    j.err = jpeg_std_error(&err);
    jpeg_create_decompress(&j);
    jpeg_mem_src(&j, wire, size);
    assert(jpeg_read_header(&j, TRUE) == JPEG_HEADER_OK);
    assert(j.image_width == WIDTH && j.image_height == HEIGHT && j.num_components == 3);
    for(int i = 0; i < 3; ++i) assert(j.comp_info[i].h_samp_factor == 1 && j.comp_info[i].v_samp_factor == 1);
    int quantizer = j.quant_tbl_ptrs[0]->quantval[0];
    jpeg_start_decompress(&j);
    while(j.output_scanline < HEIGHT) {
        JSAMPROW row = rgb[j.output_scanline];
        jpeg_read_scanlines(&j, &row, 1);
    }
    jpeg_finish_decompress(&j);
    jpeg_destroy_decompress(&j);
    return quantizer;
}

int main(void)
{
    alarm(6);
    lv_init();
    for(int pass = 0; pass < 2; pass++) {
        lv_display_t * d = lv_display_create(HEIGHT, WIDTH);
        lv_display_set_rotation(d, LV_DISPLAY_ROTATION_270);
        lv_display_set_flush_cb(d, flush);
        lv_display_set_buffers(d, buffers[0], buffers[1], sizeof(buffers[0]), LV_DISPLAY_RENDER_MODE_FULL);
        pgs_preview_open();
        lv_obj_t * bg = lv_screen_active();
        lv_obj_set_style_bg_color(bg, lv_color_hex(0xff0000), 0);
        lv_obj_set_style_bg_opa(bg, LV_OPA_COVER, 0);
        lv_refr_now(d);
        assert(!viewer);
        int fd = subscribe();
        fetch(fd, 85, false); /* Never send an uninitialized or old frame. */
        lv_refr_now(d);
        int hd = fetch(fd, 85, true);
        assert(rgb[0][0] > 240 && rgb[0][2] < 10);
        /* A UI timer can invalidate the entire page without changing a pixel. */
        lv_obj_invalidate(bg);
        lv_refr_now(d);
        fetch(fd, 85, false);
        fetch(fd, 85, false);
        assert(fetch(fd, 95, true) < hd);
        assert(fetch(fd, 65, true) > hd);
        assert(fetch(fd, 85, true) == hd);
        assert(fetch(fd, 65, true) > hd);
        /* A slow consumer skips intermediate frames, not the final one. */
        for(int i = 0; i < 12; i++) {
            lv_obj_set_style_bg_color(bg, lv_color_hex(i == 11 ? 0x0000ff : 0x00ee00 + i), 0);
            lv_refr_now(d);
        }
        fetch(fd, 65, true);
        assert(rgb[0][0] < 10 && rgb[0][2] > 240);
        if(pass == 0) {
            assert(send(fd, "!", 1, MSG_NOSIGNAL) == 1);
            assert(recv(fd, wire, 1, 0) == 0);
        }
        lv_display_delete(d);
        assert(!viewer && !monitor && listener < 0);
        assert(recv(fd, wire, 1, 0) == 0);
        close(fd);
    }
    return 0;
}
