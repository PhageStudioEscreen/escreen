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
