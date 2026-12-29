/* Run the real theme adapter and settings client on the disposable bus.
 * The fixture transfers the foreground lease with real POSIX locks. */
#include "keyboard_feed.h"
#include "pgs_wake.h"
#include <assert.h>
#include <stdio.h>
#include <unistd.h>

static keyboard_frame_t next_frame(void)
{
    for(unsigned i = 0; i < 1200; i++) {
        keyboard_frame_t f;
        keyboard_feed_take(&f);
        if(f.updated || f.count || f.reset || f.reset_live) return f;
        usleep(5000);
    }
    assert(0 && "timeout waiting for keyboard change");
}

int main(void)
{
    assert(!access(".fixture", F_OK));
    setbuf(stdout, NULL);
    int gate = pgs_wake_open();
    assert(gate >= 0 && pgs_wake_foreground(gate, true));
    unsigned state = KEYBOARD_MACRO | KEYBOARD_LAYER | KEYBOARD_LOCKS | KEYBOARD_OUTPUT | KEYBOARD_WPM;
    assert(keyboard_feed_start((keyboard_needs_t){.keys = true, .battery = true, .indicators = state}));
    unsigned seen = 0;
    while(seen != (state | KEYBOARD_BATTERY)) {
        keyboard_frame_t f = next_frame();
        assert(!f.count && !f.reset && !f.reset_live);
        if(f.updated & KEYBOARD_MACRO) assert(f.macro == 1 && f.slot1 && !f.slot2);
        if(f.updated & KEYBOARD_LAYER) assert(f.layer == 3);
        if(f.updated & KEYBOARD_LOCKS) assert(f.num_lock && f.caps_lock);
        if(f.updated & KEYBOARD_OUTPUT) assert(f.mode == 1 && f.target == 3 && f.outputs[2] == 3);
        if(f.updated & KEYBOARD_WPM) assert(f.wpm == 77);
        if(f.updated & KEYBOARD_BATTERY) assert(f.level == 68);
        seen |= f.updated;
    }
    puts("initialized");
    keyboard_frame_t f = next_frame();
    assert(f.count == 1 && !f.reset && !f.updated);
    assert(pgs_wake_foreground(gate, false));
    puts("released");
    f = next_frame();
    assert(f.reset_live && !f.count && !f.updated && !f.reset);
    assert(pgs_wake_foreground(gate, true));
    puts("reclaimed");
    f = next_frame();
    assert(f.updated == KEYBOARD_WPM && f.wpm == 0 && !f.count);
    puts("reopened");
    /* HUP on the private socket may precede the public generation signal. */
    f = next_frame();
    if(f.reset_live && !f.reset) {
        assert(!f.count && !f.updated);
        f = next_frame();
    }
    assert(f.reset && !f.count && !(f.updated & state));
    puts("retired");
    keyboard_feed_stop();
    close(gate);
    return 0;
}
