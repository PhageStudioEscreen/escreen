#include "wire.h"
#include "sample.h"
#include "reports.h"
#include "keyboard.h"
#include "keyboard_stream.h"
#include "pgs_wake.h"
#include <sys/socket.h>
#include <errno.h>
#include <fcntl.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <unistd.h>
#include <assert.h>
#include <string.h>

/* No transport worker is started by this unit test. */
void keyboard_wake(keyboard_t * k)
{
    (void)k;
}

static void stalled_reader(void)
{
    int cwd                = open(".", O_DIRECTORY | O_RDONLY | O_CLOEXEC);
    g_autofree char * root = g_dir_make_tmp("keyboard-live-XXXXXX", NULL);
    assert(cwd >= 0 && root && !chdir(root) && !mkdir("run", 0700));
    keyboard_t k = {.gate      = pgs_wake_open(),
                    .stream    = -1,
                    .enabled   = true,
                    .published = {.generation = 1, .has_indicators = true, .indicators = {.streams = PGS_KBD_KEYS}}};
    assert(k.gate >= 0);
    g_mutex_init(&k.lock);
    int sync[2];
    assert(!socketpair(AF_UNIX, SOCK_STREAM, 0, sync));
    pid_t child = fork();
    assert(child >= 0);
    char token = 0;
    if(!child) {
        close(sync[0]);
        assert(pgs_wake_foreground(k.gate, true));
        assert(write(sync[1], &token, 1) == 1 && read(sync[1], &token, 1) == 1);
        _exit(0);
    }
    close(sync[1]);
    assert(read(sync[0], &token, 1) == 1);
    int fd;
    assert(!strcmp(keyboard_stream_open(&k, child, 2, PGS_KBD_KEYS, &fd), "Conflict"));
    assert(!strcmp(keyboard_stream_open(&k, child, 1, PGS_KBD_WPM, &fd), "NotReady"));
    g_atomic_int_set(&k.off, 1);
    assert(!strcmp(keyboard_stream_open(&k, child, 1, PGS_KBD_KEYS, &fd), "AccessDenied"));
    g_atomic_int_set(&k.off, 0);
    assert(!keyboard_stream_open(&k, child, 1, PGS_KBD_KEYS, &fd));
    assert(send(fd, &token, 1, MSG_NOSIGNAL) < 0);
    int small = 4096;
    assert(!setsockopt(k.stream, SOL_SOCKET, SO_SNDBUF, &small, sizeof(small)));
    const pgs_keyboard_events_t events = {.count = PGS_KBD_KEY_LIMIT, .has_wpm = true, .wpm = 91};
    uint64_t serial                    = k.stream_serial;
    keyboard_stream_send(&k, serial - 1, &events);
    assert(recv(fd, &token, 1, MSG_DONTWAIT) < 0 && errno == EAGAIN);
    keyboard_stream_send(&k, serial, &events);
    keyboard_packet_t packet;
    assert(recv(fd, &packet, sizeof(packet), MSG_DONTWAIT) == sizeof(packet));
    assert(!packet.has_wpm && !packet.wpm);
    for(int i = 0; i < 4096 && k.stream >= 0; ++i) keyboard_stream_send(&k, serial, &events);
    assert(k.stream < 0 && !k.streams && k.stream_serial != serial);
    close(fd);
    assert(write(sync[0], &token, 1) == 1);
    close(sync[0]);
    int status;
    assert(waitpid(child, &status, 0) == child && WIFEXITED(status) && !WEXITSTATUS(status));
    close(k.gate);
    g_mutex_clear(&k.lock);
    assert(!unlink("run/pgs-wake-v1") && !rmdir("run") && !fchdir(cwd) && !rmdir(root));
    close(cwd);
}

static void readings(void)
{
    for(unsigned seen = 0; seen <= 1; seen++) {
        for(unsigned charge = 0; charge <= 255; charge++) {
            for(unsigned level = 0; level <= 255; level++) {
                bool known       = seen;
                pgs_keyboard_t k = {.has_level = true, .charge = PGS_CHARGE_ACTIVE, .level = 75};
                bool valid       = keyboard_sample(&k, &known, charge, level);
                assert(k.has_level == (level < 101 && !(charge == 0 && level == 100 && !seen)));
                assert(k.level == (k.has_level ? level : 0));
                assert((unsigned)k.charge == (charge == 1 || charge == 2 ? charge : 0));
                assert(known == (seen || k.has_level));
                assert(valid == (k.has_level || k.charge != PGS_CHARGE_UNKNOWN));
            }
        }
    }
}

static void frames(void)
{
    pgs_keyboard_indicators_t state = {0};
    pgs_keyboard_events_t batch     = {0};
    uint8_t data[64]                = {ESCREEN_REPORT_ID_ESCREEN_INPUT, id_scr_get_led, 3};
    for(unsigned n = 0; n <= 64; n++)
        if(n != 22) keyboard_decode(&state, &batch, PGS_KBD_LIVE_MASK, data, n);
    assert(!state.known);
    for(unsigned id = 0; id <= 255; id++) {
        if(id == ESCREEN_REPORT_ID_ESCREEN_INPUT || id == ESCREEN_REPORT_ID_MONITOR_INPUT) continue;
        data[0] = id;
        keyboard_decode(&state, &batch, PGS_KBD_LIVE_MASK, data, 22);
    }
    data[0] = ESCREEN_REPORT_ID_ESCREEN_INPUT;
    data[1] = id_scr_get_bat;
    keyboard_decode(&state, &batch, PGS_KBD_LIVE_MASK, data, 22);
    data[1] = id_scr_get_sleep;
    keyboard_decode(&state, &batch, PGS_KBD_LIVE_MASK, data, 22);
    assert(!state.known);
    data[1] = id_scr_get_layer;
    keyboard_decode(&state, &batch, PGS_KBD_LIVE_MASK, data, 22);
    data[2] = 7;
    keyboard_decode(&state, &batch, PGS_KBD_LIVE_MASK, data, 22);
    assert(state.known == 2 && state.layer == 7);
    data[0] = ESCREEN_REPORT_ID_MONITOR_INPUT;
    data[7] = 1;
    for(unsigned n = 0; n <= 64; n++)
        if(n != 8 && n != 9) keyboard_decode(&state, &batch, PGS_KBD_LIVE_MASK, data, n);
    assert(!batch.count);
    for(unsigned i = 0; i < 100; i++) {
        data[1] = i;
        keyboard_decode(&state, &batch, PGS_KBD_LIVE_MASK, data, 8 + i % 2);
    }
    assert(batch.count == 64 && batch.keys[63] == 63);
    data[0] = ESCREEN_REPORT_ID_ESCREEN_INPUT;
    data[1] = id_scr_get_led;
    keyboard_decode(&state, &batch, PGS_KBD_LIVE_MASK, data, 22);
    assert(state.known == 6 && state.leds == 3);
    data[1] = id_scr_get_wpm;
    keyboard_decode(&state, &batch, 0, data, 22);
    assert(!batch.has_wpm);
    keyboard_decode(&state, &batch, PGS_KBD_WPM, data, 22);
    assert(batch.has_wpm && batch.wpm == 7 && state.known == (PGS_KBD_LAYER | PGS_KBD_LOCKS));
    data[1] = id_scr_get_layer;
    data[2] = 9;
    keyboard_decode(&state, &batch, 0, data, 22);
    assert(state.layer == 0xff);
    data[1] = id_scr_get_output;
    memset(data + 2, 0xff, 8);
    keyboard_decode(&state, &batch, 0, data, 22);
    assert(!state.mode && !state.target && !state.outputs[5]);
    batch   = (pgs_keyboard_events_t){0};
    data[0] = ESCREEN_REPORT_ID_MONITOR_INPUT;
    data[7] = 0;
    keyboard_decode(&state, &batch, PGS_KBD_KEYS, data, 8);
    data[7] = 1;
    keyboard_decode(&state, &batch, PGS_KBD_WPM, data, 8);
    assert(!batch.count);
}

static void wire_cases(void)
{
    pgs_keyboard_t valid = {.valid        = true,
                            .sequence     = 8,
                            .generation   = 3,
                            .protocol     = 1,
                            .has_protocol = true,
                            .port         = "serial2-0",
                            .instance     = "0013:4152:A401.0001",
                            .link         = "Ready",
                            .sample       = "Fresh",
                            .level        = 95,
                            .has_level    = true,
                            .charge       = PGS_CHARGE_ACTIVE};
    for(unsigned variant = 0; variant < 3; ++variant) {
        pgs_keyboard_t k = valid, out;
        k.has_indicators = true;
        k.indicators     = (pgs_keyboard_indicators_t){.known   = PGS_KBD_ALL_INDICATORS,
                                                       .streams = PGS_KBD_LIVE_MASK,
                                                       .macro   = 1,
                                                       .slot1   = 1,
                                                       .layer   = 7,
                                                       .leds    = 2,
                                                       .mode    = 1,
                                                       .target  = 1,
                                                       .outputs = {1, 2, 3, 4, 5, 6}};
        if(variant == 1) k.indicators.layer = 8;
        if(variant == 2) k.indicators.streams = 8;
        GVariantBuilder b;
        g_variant_builder_init(&b, G_VARIANT_TYPE_VARDICT);
        g_variant_builder_add(&b, "{sv}", "keyboard", keyboard_pack(&k));
        g_autoptr(GVariant) caps = g_variant_ref_sink(g_variant_builder_end(&b));
        assert(keyboard_unpack(caps, &out) && out.level == 95);
        assert(variant ? !out.has_indicators : pgs_keyboard_equal(&k, &out));
    }
    /* Preserve unknown additions; never silently choose one of two
     * same-name fields, even when they carry the same value. */
    for(int duplicate = 0; duplicate <= 1; duplicate++) {
        g_autoptr(GVariant) original = g_variant_ref_sink(keyboard_pack(&valid));
        GVariantBuilder inner, outer;
        g_variant_builder_init(&inner, G_VARIANT_TYPE_VARDICT);
        for(gsize i = 0; i < g_variant_n_children(original); i++) {
            g_autoptr(GVariant) item = g_variant_get_child_value(original, i);
            g_variant_builder_add_value(&inner, item);
        }
        g_variant_builder_add(&inner, "{sv}", duplicate ? "level" : "future", g_variant_new_uint32(95));
        g_variant_builder_init(&outer, G_VARIANT_TYPE_VARDICT);
        g_variant_builder_add(&outer, "{sv}", "keyboard", g_variant_builder_end(&inner));
        g_autoptr(GVariant) caps = g_variant_ref_sink(g_variant_builder_end(&outer));
        pgs_keyboard_t unpacked;
        assert(keyboard_unpack(caps, &unpacked) == !duplicate);
        assert(duplicate ? !unpacked.valid : pgs_keyboard_equal(&valid, &unpacked));
    }
    for(int i = 0; i <= 13; i++) {
        pgs_keyboard_t k = valid, out;
        if(i == 1) k.sequence = 0;
        if(i == 2) k.generation = 0;
        if(i == 3) k.has_protocol = false;
        if(i == 4) k.level = 101;
        if(i == 5) strcpy(k.sample, "Empty");
        if(i == 6) strcpy(k.link, "Waiting");
        if(i == 7) strcpy(k.port, "../serial0-0");
        if(i == 8) strcpy(k.instance, "bad-name");
        if(i == 9) k.protocol = 2;
        GVariantBuilder b;
        g_variant_builder_init(&b, G_VARIANT_TYPE_VARDICT);
        if(i != 10) g_variant_builder_add(&b, "{sv}", "keyboard", keyboard_pack(&k));
        if(i == 11) g_variant_builder_add(&b, "{sv}", "keyboard", keyboard_pack(&k));
        if(i == 12 || i == 13) {
            g_variant_builder_clear(&b);
            g_variant_builder_init(&b, G_VARIANT_TYPE_VARDICT);
            GVariantDict dict;
            GVariant * d = g_variant_ref_sink(keyboard_pack(&k));
            g_variant_dict_init(&dict, d);
            if(i == 12)
                g_variant_dict_insert(&dict, "level", "s", "95");
            else
                g_variant_dict_insert(&dict, "version", "u", 2);
            g_variant_builder_add(&b, "{sv}", "keyboard", g_variant_dict_end(&dict));
            g_variant_unref(d);
        }
        g_autoptr(GVariant) caps = g_variant_ref_sink(g_variant_builder_end(&b));
        assert(keyboard_unpack(caps, &out) == (i == 0));
        if(!i)
            assert(pgs_keyboard_equal(&k, &out) && out.sequence == 8);
        else
            assert(!out.valid && !out.has_level);
    }
}

int main(void)
{
    stalled_reader();
    readings();
    frames();
    wire_cases();
    return 0;
}
