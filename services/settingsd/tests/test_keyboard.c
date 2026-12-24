#include "wire.h"
#include "sample.h"
#include "keyboard_hidraw.h"
#include <assert.h>
#include <string.h>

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
    keyboard_batch_t batch = {0};
    uint8_t data[64]       = {ESCREEN_REPORT_ID_ESCREEN_INPUT, id_scr_get_led, 3};
    for(unsigned n = 0; n <= 64; n++)
        if(n != 22) keyboard_batch_receive(&batch, data, n);
    assert(!batch.updated);
    for(unsigned id = 0; id <= 255; id++) {
        if(id == ESCREEN_REPORT_ID_ESCREEN_INPUT || id == ESCREEN_REPORT_ID_MONITOR_INPUT) continue;
        data[0] = id;
        keyboard_batch_receive(&batch, data, 22);
    }
    data[0] = ESCREEN_REPORT_ID_ESCREEN_INPUT;
    data[1] = id_scr_get_bat;
    keyboard_batch_receive(&batch, data, 22);
    data[1] = id_scr_get_sleep;
    keyboard_batch_receive(&batch, data, 22);
    assert(!batch.updated);
    data[1] = id_scr_get_layer;
    keyboard_batch_receive(&batch, data, 22);
    data[2] = 7;
    keyboard_batch_receive(&batch, data, 22);
    assert(batch.updated == 2 && batch.fields[1][0] == 7);
    data[0] = ESCREEN_REPORT_ID_MONITOR_INPUT;
    data[7] = 1;
    for(unsigned n = 0; n <= 64; n++)
        if(n != 8 && n != 9) keyboard_batch_receive(&batch, data, n);
    assert(!batch.count);
    for(unsigned i = 0; i < 100; i++) {
        data[1] = i;
        keyboard_batch_receive(&batch, data, 8 + i % 2);
    }
    assert(batch.count == 64 && batch.keys[63] == 63);
    data[0] = ESCREEN_REPORT_ID_ESCREEN_INPUT;
    data[1] = id_scr_get_led;
    keyboard_batch_receive(&batch, data, 22);
    assert(batch.updated == 6 && batch.fields[2][0] == 7);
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
    readings();
    frames();
    wire_cases();
    return 0;
}
