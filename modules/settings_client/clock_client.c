#include "clock_wire.h"

static const char * failure(GError * error, bool saving)
{
    g_autofree char * name            = g_dbus_error_get_remote_error(error);
    static const char * const known[] = {"AccessDenied",    "NotReady",          "Conflict",      "ReadOnly",
                                         "StorageError",    "UnsupportedSchema", "InvalidChange", "WriteFailed",
                                         "CommitUncertain", "ZoneUnavailable"};
    if(name && g_str_has_prefix(name, SETTINGS_ERROR))
        for(unsigned i = 0; i < G_N_ELEMENTS(known); ++i)
            if(!strcmp(name + strlen(SETTINGS_ERROR), known[i])) return known[i];
    if(g_error_matches(error, G_DBUS_ERROR, G_DBUS_ERROR_ACCESS_DENIED)) return "AccessDenied";
    if(g_error_matches(error, G_DBUS_ERROR, G_DBUS_ERROR_UNKNOWN_METHOD) ||
       g_error_matches(error, G_DBUS_ERROR, G_DBUS_ERROR_UNKNOWN_INTERFACE) ||
       g_error_matches(error, G_DBUS_ERROR, G_DBUS_ERROR_UNKNOWN_OBJECT))
        return "Unsupported";
    if(g_error_matches(error, G_DBUS_ERROR, G_DBUS_ERROR_SERVICE_UNKNOWN)) return "Offline";
    return saving ? "CommitUncertain" : "Offline";
}

static const char * call(pgs_clock_snapshot_t * out, const pgs_clock_snapshot_t * base, const char * id, bool hour_24)
{
    if(!out) return "InvalidChange";
    g_autoptr(GDBusConnection) bus = settings_connect(NULL);
    if(!bus) return "Offline";
    g_autoptr(GError) error = NULL;
    GVariant * params       = base ? g_variant_new("(susb)", base->epoch, base->revision, id, hour_24) : NULL;
    g_autoptr(GVariant) reply =
        g_dbus_connection_call_sync(bus, SETTINGS_BUS, CLOCK_PATH, CLOCK_IFACE, base ? "SetClock" : "GetClock", params,
                                    G_VARIANT_TYPE(CLOCK_REPLY), G_DBUS_CALL_FLAGS_NO_AUTO_START, 3000, NULL, &error);
    if(!reply) return failure(error, base != NULL);
    const char *epoch, *zone;
    guint revision;
    gboolean format, writable, applied;
    g_variant_get(reply, "(&su&sbbb)", &epoch, &revision, &zone, &format, &writable, &applied);
    if(!g_uuid_string_is_valid(epoch) || !clock_zone(zone)) return base ? "CommitUncertain" : "Unsupported";
    *out = (pgs_clock_snapshot_t){.revision = revision, .hour_24 = format, .writable = writable, .applied = applied};
    g_strlcpy(out->epoch, epoch, sizeof(out->epoch));
    g_strlcpy(out->timezone, zone, sizeof(out->timezone));
    return "OK";
}

const char * pgs_clock_read(pgs_clock_snapshot_t * out)
{
    return call(out, NULL, NULL, false);
}

const char * pgs_clock_save(const pgs_clock_snapshot_t * base, const char * id, bool hour_24,
                            pgs_clock_snapshot_t * out)
{
    if(!base || !memchr(base->epoch, 0, sizeof(base->epoch)) || !g_uuid_string_is_valid(base->epoch) || !clock_zone(id))
        return "InvalidChange";
    return call(out, base, id, hour_24);
}
