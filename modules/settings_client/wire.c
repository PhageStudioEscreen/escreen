#include "wire.h"

GDBusConnection * settings_connect(GCancellable * cancel)
{
#ifdef SETTINGS_TEST
    const char * address = g_getenv("PGS_TEST_BUS_ADDRESS");
    if(!address || !g_str_has_prefix(address, "unix:")) return NULL;
#else
    const char * address = "unix:path=/run/dbus/system_bus_socket";
#endif
    return g_dbus_connection_new_for_address_sync(
        address, G_DBUS_CONNECTION_FLAGS_AUTHENTICATION_CLIENT | G_DBUS_CONNECTION_FLAGS_MESSAGE_BUS_CONNECTION, NULL,
        cancel, NULL);
}

GVariant * pref_dictionary(const preferences_t * p, unsigned mask)
{
    GVariantBuilder builder;
    g_variant_builder_init(&builder, G_VARIANT_TYPE_VARDICT);
    for(int i = 0; i < PREF_COUNT; i++) {
        if(!(mask & PREF_BIT(i))) continue;
        GVariant * value =
            pref_fields[i].boolean ? g_variant_new_boolean(p->value[i]) : g_variant_new_uint32(p->value[i]);
        g_variant_builder_add(&builder, "{sv}", pref_fields[i].name, value);
    }
    return g_variant_builder_end(&builder);
}

bool pref_unpack(GVariant * dict, preferences_t * p, unsigned * mask)
{
    GVariantIter iter;
    const char * key;
    GVariant * value;
    *mask = 0;
    g_variant_iter_init(&iter, dict);
    while(g_variant_iter_next(&iter, "{&sv}", &key, &value)) {
        int i   = pref_index(key);
        bool ok = i >= 0 && !(*mask & PREF_BIT(i)) &&
                  g_variant_is_of_type(value, pref_fields[i].boolean ? G_VARIANT_TYPE_BOOLEAN : G_VARIANT_TYPE_UINT32);
        if(ok) {
            *mask |= PREF_BIT(i);
            p->value[i] = pref_fields[i].boolean ? (uint32_t)g_variant_get_boolean(value) : g_variant_get_uint32(value);
        }
        g_variant_unref(value);
        if(!ok) return false;
    }
    return true;
}

GVariant * display_pack(const pgs_display_t * d)
{
    GVariantBuilder b;
    g_variant_builder_init(&b, G_VARIANT_TYPE_VARDICT);
    g_variant_builder_add(&b, "{sv}", "version", g_variant_new_uint32(1));
    g_variant_builder_add(&b, "{sv}", "sequence", g_variant_new_uint64(d->sequence));
    g_variant_builder_add(&b, "{sv}", "driver", g_variant_new_string(d->driver));
    g_variant_builder_add(&b, "{sv}", "mode", g_variant_new_string(d->mode));
    g_variant_builder_add(&b, "{sv}", "status", g_variant_new_string(d->status));
    g_variant_builder_add(&b, "{sv}", "readback", g_variant_new_string(d->readback));
    g_variant_builder_add(&b, "{sv}", "reason", g_variant_new_string(d->reason));
    g_variant_builder_add(&b, "{sv}", "can_set", g_variant_new_boolean(d->can_set));
    g_variant_builder_add(&b, "{sv}", "can_dim", g_variant_new_boolean(d->can_dim));
    g_variant_builder_add(&b, "{sv}", "can_off", g_variant_new_boolean(d->can_off));
    if(d->max_raw) {
        g_variant_builder_add(&b, "{sv}", "max_raw", g_variant_new_uint32(d->max_raw));
        g_variant_builder_add(&b, "{sv}", "min_visible_raw", g_variant_new_uint32(d->min_visible_raw));
    }
    if(d->has_request) g_variant_builder_add(&b, "{sv}", "requested_raw", g_variant_new_uint32(d->requested_raw));
    if(d->has_observation) g_variant_builder_add(&b, "{sv}", "observed_raw", g_variant_new_uint32(d->observed_raw));
    return g_variant_builder_end(&b);
}

static bool display_string(GVariant * dict, const char * key, char * dst, size_t n, const char * const choices[])
{
    const char * src;
    if(!g_variant_lookup(dict, key, "&s", &src) || strlen(src) >= n || (choices && !g_strv_contains(choices, src)))
        return false;
    strcpy(dst, src);
    return true;
}

bool display_unpack(GVariant * caps, pgs_display_t * out)
{
    *out = (pgs_display_t){0};
    /* Don't let two contradictory display sections select whichever
     * capability happened to be serialized first. Preferences stay usable. */
    g_autoptr(GVariant) dict = NULL;
    GVariantIter entries;
    const char * name;
    GVariant * section;
    g_variant_iter_init(&entries, caps);
    while(g_variant_iter_next(&entries, "{&sv}", &name, &section)) {
        if(strcmp(name, "display")) {
            g_variant_unref(section);
            continue;
        }
        if(dict || !g_variant_is_of_type(section, G_VARIANT_TYPE_VARDICT)) {
            g_variant_unref(section);
            return false;
        }
        dict = section;
    }
    if(!dict) return false;
    static const char * const drivers[] = {"none", "dcs", "pwm", NULL};
    static const char * const modes[]   = {"Active", "Dimmed", "Off", NULL};
    static const char * const states[]  = {"PreferencesOnly", "Waiting", "Applying", "Accepted",
                                           "Verified",        "Failed",  NULL};
    static const char * const reads[]   = {"none", "cached", "hardware", NULL};
    pgs_display_t d                     = {0};
    unsigned version;
    gboolean set, dim, off;
    if(!g_variant_lookup(dict, "version", "u", &version) || version != 1 ||
       !g_variant_lookup(dict, "sequence", "t", &d.sequence) || !g_variant_lookup(dict, "can_set", "b", &set) ||
       !g_variant_lookup(dict, "can_dim", "b", &dim) || !g_variant_lookup(dict, "can_off", "b", &off) ||
       !display_string(dict, "driver", d.driver, sizeof(d.driver), drivers) ||
       !display_string(dict, "mode", d.mode, sizeof(d.mode), modes) ||
       !display_string(dict, "status", d.status, sizeof(d.status), states) ||
       !display_string(dict, "readback", d.readback, sizeof(d.readback), reads) ||
       !display_string(dict, "reason", d.reason, sizeof(d.reason), NULL))
        return false;
    GVariantIter iter;
    GVariant * value;
    const char * key;
    g_autoptr(GHashTable) seen = g_hash_table_new_full(g_str_hash, g_str_equal, g_free, NULL);
    g_variant_iter_init(&iter, dict);
    while(g_variant_iter_next(&iter, "{&sv}", &key, &value)) {
        bool raw = !strcmp(key, "max_raw") || !strcmp(key, "min_visible_raw") || !strcmp(key, "observed_raw") ||
                   !strcmp(key, "requested_raw");
        bool ok = g_hash_table_add(seen, g_strdup(key)) && (!raw || g_variant_is_of_type(value, G_VARIANT_TYPE_UINT32));
        g_variant_unref(value);
        if(!ok) return false;
    }
    bool max          = g_variant_lookup(dict, "max_raw", "u", &d.max_raw);
    bool min          = g_variant_lookup(dict, "min_visible_raw", "u", &d.min_visible_raw);
    d.has_request     = g_variant_lookup(dict, "requested_raw", "u", &d.requested_raw);
    d.has_observation = g_variant_lookup(dict, "observed_raw", "u", &d.observed_raw);
    bool confirmed    = !strcmp(d.status, "Verified") || !strcmp(d.status, "Accepted");
    bool blank        = !strcmp(d.mode, "Off");
    if(!d.sequence || (confirmed && (!set || !d.has_request || blank != (d.requested_raw == 0))) || (blank && !off) ||
       (d.has_request && d.requested_raw && d.requested_raw < d.min_visible_raw) ||
       (confirmed && d.has_observation && d.observed_raw != d.requested_raw) ||
       (d.has_observation && !strcmp(d.readback, "none")) ||
       (!strcmp(d.driver, "pwm") && !strcmp(d.readback, "hardware")) || max != min ||
       (max && (!d.min_visible_raw || d.max_raw < d.min_visible_raw)) || (set && (!max || !strcmp(d.driver, "none"))) ||
       ((off || dim) && !set) || ((d.has_request || d.has_observation) && !max) || d.observed_raw > d.max_raw ||
       d.requested_raw > d.max_raw ||
       (!strcmp(d.status, "Verified") && (blank || strcmp(d.readback, "hardware") || !d.has_request ||
                                          !d.has_observation || d.observed_raw != d.requested_raw)))
        return false;
    d.can_set = set;
    d.can_dim = dim;
    d.can_off = off;
    d.valid   = true;
    *out      = d;
    return true;
}
