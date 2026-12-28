"""Run the board input parser over a private socketpair; no DRM, UART or global socket."""
from pathlib import Path
import subprocess
import tempfile
import unittest

ROOT = Path(__file__).resolve().parents[2]

STUB = r"""
#include <stdbool.h>
typedef int lv_indev_t;
typedef struct {struct {int x, y;} point; int state;} lv_indev_data_t;
enum {LV_INDEV_STATE_RELEASED, LV_INDEV_STATE_PRESSED, LV_INDEV_TYPE_POINTER};
static int resets;
#define lv_indev_reset(i, o) (++resets)
#define lv_indev_delete(i) ((void)0)
#define lv_indev_create() ((lv_indev_t *)1)
#define lv_display_get_default() 1
#define lv_indev_set_type(i, type) ((void)0)
#define lv_indev_set_read_cb(i, cb) ((void)0)
#define lv_timer_set_period(t, period) ((void)0)
"""

TEST = r"""
#include "pgs_pointer.c"
#include <assert.h>
static bool blocked;
bool pgs_input_blocked(uint64_t us) { (void)us; return blocked; }
static int peer;
static lv_indev_data_t event;

static void emit(char op, int px, int py, int age)
{
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    uint32_t stamp = (uint32_t)((uint64_t)ts.tv_sec * 1000 + ts.tv_nsec / 1000000) - age;
    uint8_t packet[9] = {op, px & 255, px >> 8, py & 255, py >> 8};
    memcpy(packet+5, &stamp, 4);
    assert(send(peer, packet, 9, 0) == 9);
    read_pointer(NULL, &event);
}

int main(void)
{
    int pair[2];
    assert(socketpair(AF_UNIX, SOCK_SEQPACKET | SOCK_NONBLOCK, 0, pair) == 0);
    client = pair[0]; peer = pair[1];
    emit('D', 0, 0, 0);
    assert(event.state && event.point.x == 239 && !event.point.y);
    emit('M', 535, 239, 0);
    assert(event.state && !event.point.x && event.point.y == 535);
    emit('H', 100, 20, 0);
    assert(event.state);
    emit('U', 100, 20, 0);
    assert(!event.state && !resets);
    emit('D', 536, 1, 0);
    assert(!event.state);
    emit('D', 1, 1, 400);
    assert(!event.state);
    emit('D', 1, 1, 0);
    blocked = true;
    emit('U', 1, 1, 0);
    assert(!event.state && resets == 1);
    blocked = false;
    emit('D', 1, 1, 0);
    last -= 500;
    read_pointer(NULL, &event);
    assert(!event.state && resets == 2);
    emit('D', 1, 1, 0);
    emit('C', 1, 1, 0);
    assert(!event.state && resets == 3);
    emit('D', 1, 1, 0);
    close(peer);
    read_pointer(NULL, &event);
    assert(!event.state && resets == 4 && client == -1);
    return 0;
}
"""


class Pointer(unittest.TestCase):
    def test_edges_drag_wake_timeout_and_disconnect(self):
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            (root/"lvgl").mkdir()
            (root/"lvgl/lvgl.h").write_text(STUB)
            (root/"test.c").write_text(TEST)
            subprocess.run(["gcc", "-Wall", "-Werror", "-I", root, "-I", ROOT/"utils", root/"test.c",
                            "-o", root/"test"], check=True, timeout=15)
            subprocess.run([root/"test"], check=True, timeout=5)
