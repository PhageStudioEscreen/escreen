#include "wire.h"
#include <string.h>

static const char * const scopes[]  = {"details", "battery", "theme", "indicators"};
static const char * const charges[] = {"Unknown", "Idle", "Charging", NULL};
static const char * const links[]   = {"Disabled", "Absent",      "Waiting",     "Ambiguous", "Probing",
                                       "Ready",    "Unsupported", "Unavailable", NULL};
static const char * const samples[] = {"Empty", "Fresh", "Stale", NULL};

const char * keyboard_scope_name(pgs_keyboard_scope_t scope)
{
    return (unsigned)scope < G_N_ELEMENTS(scopes) ? scopes[scope] : NULL;
}

/* Fixed typed fields, not a HID buffer. Unknown versions or malformed
 * optional indicators must not invalidate a good protocol/battery sample. */
#define STATUS_TYPE "(yy(ybb)yy(yyyyyyyy))"

static GVariant * pack_indicators(const pgs_keyboard_indicators_t * v)
{
    const uint8_t * o = v->outputs;
    return g_variant_new(STATUS_TYPE, v->known, v->streams, v->macro, v->slot1, v->slot2, v->layer, v->leds, v->mode,
                         v->target, o[0], o[1], o[2], o[3], o[4], o[5]);
}

static bool unpack_indicators(GVariant * dict, pgs_keyboard_indicators_t * out)
{
    pgs_keyboard_indicators_t v = {0};
    uint8_t * o                 = v.outputs;
    gboolean slot1, slot2;
    if(!g_variant_lookup(dict, "status-v1", STATUS_TYPE, &v.known, &v.streams, &v.macro, &slot1, &slot2, &v.layer,
                         &v.leds, &v.mode, &v.target, &o[0], &o[1], &o[2], &o[3], &o[4], &o[5]))
        return false;
    if((v.known & ~PGS_KBD_ALL_INDICATORS) || (v.streams & ~PGS_KBD_LIVE_MASK) || v.macro > 5 ||
       (v.layer >= 8 && v.layer != 0xff) || v.leds > 3 || v.mode > 4 || v.target > 6)
        return false;
    for(unsigned i = 0; i < G_N_ELEMENTS(v.outputs); ++i)
        if(o[i] > 7) return false;
    v.slot1 = slot1;
    v.slot2 = slot2;
    *out    = v;
    return true;
}

GVariant * keyboard_pack(const pgs_keyboard_t * k)
{
    GVariantBuilder b;
    g_variant_builder_init(&b, G_VARIANT_TYPE_VARDICT);
    g_variant_builder_add(&b, "{sv}", "version", g_variant_new_uint32(1));
    g_variant_builder_add(&b, "{sv}", "sequence", g_variant_new_uint64(k->sequence));
    g_variant_builder_add(&b, "{sv}", "generation", g_variant_new_uint64(k->generation));
    g_variant_builder_add(&b, "{sv}", "link", g_variant_new_string(k->link));
    g_variant_builder_add(&b, "{sv}", "sample", g_variant_new_string(k->sample));
    g_variant_builder_add(&b, "{sv}", "charge", g_variant_new_string(charges[k->charge]));
    g_variant_builder_add(&b, "{sv}", "reason", g_variant_new_string(k->reason));
    if(*k->port) {
        g_variant_builder_add(&b, "{sv}", "port", g_variant_new_string(k->port));
        g_variant_builder_add(&b, "{sv}", "instance", g_variant_new_string(k->instance));
    }
    if(k->has_protocol) g_variant_builder_add(&b, "{sv}", "protocol", g_variant_new_uint32(k->protocol));
    if(k->has_level) g_variant_builder_add(&b, "{sv}", "level", g_variant_new_uint32(k->level));
    if(k->has_indicators) g_variant_builder_add(&b, "{sv}", "status-v1", pack_indicators(&k->indicators));
    return g_variant_builder_end(&b);
}

static bool copy_string(GVariant * dict, const char * key, char * out, size_t size, const char * const * allowed)
{
    const char * s;
    if(!g_variant_lookup(dict, key, "&s", &s) || strlen(s) >= size || (allowed && !g_strv_contains(allowed, s)))
        return false;
    strcpy(out, s);
    return true;
}

static bool identity(const char * port, const char * instance)
{
    if(strncmp(port, "serial", 6)) return false;
    const char * sep = port + 6 + strspn(port + 6, "0123456789");
    if(sep == port + 6 || *sep != '-' || !sep[1] || sep[1 + strspn(sep + 1, "0123456789")]) return false;
    if(strlen(instance) < 19 || strncmp(instance, "0013:", 5) || instance[9] != ':' || instance[14] != '.')
        return false;
    for(size_t i = 5; instance[i]; i++)
        if(i != 9 && i != 14 && !g_ascii_isxdigit(instance[i])) return false;
    return true;
}

bool keyboard_unpack(GVariant * caps, pgs_keyboard_t * out)
{
    *out = (pgs_keyboard_t){0};
    GVariantIter iter;
    const char * key;
    GVariant * value;
    g_autoptr(GVariant) dict = NULL;
    g_variant_iter_init(&iter, caps);
    while(g_variant_iter_next(&iter, "{&sv}", &key, &value)) {
        if(strcmp(key, "keyboard")) {
            g_variant_unref(value);
            continue;
        }
        if(dict || !g_variant_is_of_type(value, G_VARIANT_TYPE_VARDICT)) {
            g_variant_unref(value);
            return false;
        }
        dict = value;
    }
    if(!dict) return false;
    g_autoptr(GHashTable) seen = g_hash_table_new_full(g_str_hash, g_str_equal, g_free, NULL);
    g_variant_iter_init(&iter, dict);
    while(g_variant_iter_next(&iter, "{&sv}", &key, &value)) {
        bool unique = g_hash_table_add(seen, g_strdup(key));
        g_variant_unref(value);
        if(!unique) return false;
    }
    pgs_keyboard_t k = {0};
    unsigned version, protocol, level;
    char charge[12];
    if(!g_variant_lookup(dict, "version", "u", &version) || version != 1 ||
       !g_variant_lookup(dict, "sequence", "t", &k.sequence) || !k.sequence ||
       !g_variant_lookup(dict, "generation", "t", &k.generation) || !k.generation ||
       !copy_string(dict, "link", k.link, sizeof(k.link), links) ||
       !copy_string(dict, "sample", k.sample, sizeof(k.sample), samples) ||
       !copy_string(dict, "charge", charge, sizeof(charge), charges) ||
       !copy_string(dict, "reason", k.reason, sizeof(k.reason), NULL) ||
       k.reason[strspn(k.reason, "abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789")])
        return false;
    k.charge = !strcmp(charge, "Idle")       ? PGS_CHARGE_IDLE
               : !strcmp(charge, "Charging") ? PGS_CHARGE_ACTIVE
                                             : PGS_CHARGE_UNKNOWN;
    if(g_hash_table_contains(seen, "port") || g_hash_table_contains(seen, "instance")) {
        if(!copy_string(dict, "port", k.port, sizeof(k.port), NULL) ||
           !copy_string(dict, "instance", k.instance, sizeof(k.instance), NULL) || !identity(k.port, k.instance))
            return false;
    }
    if(g_hash_table_contains(seen, "protocol")) {
        if(!*k.port || !g_variant_lookup(dict, "protocol", "u", &protocol) || protocol > UINT16_MAX) return false;
        k.has_protocol = true;
        k.protocol     = protocol;
    }
    if(g_hash_table_contains(seen, "level")) {
        if(!g_variant_lookup(dict, "level", "u", &level) || level > 100) return false;
        k.has_level = true;
        k.level     = level;
    }
    bool ready = !strcmp(k.link, "Ready");
    if(ready && (!k.has_protocol || k.protocol != 1)) return false;
    if(!ready && (strcmp(k.sample, "Empty") || (k.has_protocol && strcmp(k.link, "Unsupported")))) return false;
    if((k.has_level || k.charge != PGS_CHARGE_UNKNOWN) != !strcmp(k.sample, "Fresh")) return false;
    k.has_indicators = ready && unpack_indicators(dict, &k.indicators);
    k.valid          = true;
    *out             = k;
    return true;
}
