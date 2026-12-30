#include "clock.h"
#include <fcntl.h>
#include <stdio.h>
#include <sys/stat.h>
#include <unistd.h>

#define PREFS "clock.json"
#define ZONES "usr/share/zoneinfo/"

typedef struct
{
    const char * zone;
    guint revision;
    bool hour_24;
} clock_pref_t;

/* The daemon has chdir'd to /, or to the private integration fixture. */
static bool installed(const char * zone)
{
    g_autofree char * path = g_canonicalize_filename(ZONES, NULL);
    g_autofree char * file = g_build_filename(path, zone, NULL);
    if(!g_file_test(file, G_FILE_TEST_IS_REGULAR)) return false;
    g_autoptr(GTimeZone) tz = g_time_zone_new_identifier(file);
    return tz != NULL;
}

static const char * linked_zone(void)
{
    g_autofree char * link = g_file_read_link("etc/localtime", NULL);
    if(!link) return NULL;
    if(g_str_has_prefix(link, "../" ZONES)) return clock_zone(link + strlen("../" ZONES));
    if(g_str_has_prefix(link, "/" ZONES)) return clock_zone(link + strlen("/" ZONES));
    return NULL;
}

static bool timezone_file(void)
{
    struct stat st;
    return !lstat("etc/timezone", &st) && S_ISREG(st.st_mode) && st.st_size <= 128;
}

static bool matches(const char * zone)
{
    g_autofree char * name = NULL;
    return !g_strcmp0(zone, linked_zone()) && installed(zone) && timezone_file() &&
           g_file_get_contents("etc/timezone", &name, NULL, NULL) && !strcmp(g_strchomp(name), zone);
}

static const char * load(const store_t * s, clock_pref_t * pref)
{
    if(s->dir < 0 || store_reload_needed(s)) return "StorageError";
    g_autofree char * text = NULL;
    file_status_t status   = store_read_file(s->dir, PREFS, &text);
    if(status == MISSING) {
        /* Respect a recognized factory/system zone. Never silently rewrite an
         * unrecognized administrator configuration as the product default. */
        *pref = (clock_pref_t){.zone = linked_zone(), .hour_24 = true};
        return pref->zone ? NULL : "ZoneUnavailable";
    }
    if(status != VALID) return "StorageError";
    cJSON * root = config_json(text);
    if(!root) return "StorageError";
    uint32_t version;
    const char * error   = "StorageError";
    const cJSON * format = cJSON_GetObjectItemCaseSensitive(root, "hour_24");
    if(!config_number(cJSON_GetObjectItemCaseSensitive(root, "schema_version"), &version) || version != 1 ||
       cJSON_GetArraySize(root) != 4)
        error = "UnsupportedSchema";
    else if(config_number(cJSON_GetObjectItemCaseSensitive(root, "revision"), &pref->revision) && pref->revision &&
            cJSON_IsBool(format)) {
        pref->zone    = clock_zone(cJSON_GetStringValue(cJSON_GetObjectItemCaseSensitive(root, "timezone")));
        pref->hour_24 = cJSON_IsTrue(format);
        if(pref->zone) error = NULL;
    }
    cJSON_Delete(root);
    return error;
}

static bool managed(void)
{
    return linked_zone() && timezone_file() && !access("etc", W_OK);
}

/* Stage both files before committing userdata. clock.json is authoritative;
 * after a power cut replay its projection on startup, without setting UTC. */
static const char * apply(const store_t * s, const clock_pref_t * next, bool persist)
{
    if(!installed(next->zone)) return "ZoneUnavailable";
    bool project           = !matches(next->zone);
    char directory[]       = "etc/.pgs-clock-XXXXXX";
    g_autofree char * name = NULL;
    g_autofree char * link = NULL;
    const char * error     = "WriteFailed";
    if(project) {
        if(!managed() || !g_mkdtemp(directory)) return "ReadOnly";
        name                     = g_build_filename(directory, "timezone", NULL);
        link                     = g_build_filename(directory, "localtime", NULL);
        g_autofree char * target = g_strconcat("../" ZONES, next->zone, NULL);
        g_autofree char * text   = g_strconcat(next->zone, "\n", NULL);
        if(symlink(target, link) ||
           !g_file_set_contents_full(name, text, -1, G_FILE_SET_CONTENTS_DURABLE | G_FILE_SET_CONTENTS_CONSISTENT, 0644,
                                     NULL) ||
           chmod(name, 0644))
            goto done;
    }
    if(persist) {
        g_autofree char * text =
            g_strdup_printf("{\"schema_version\":1,\"revision\":%u,\"timezone\":\"%s\",\"hour_24\":%s}\n",
                            next->revision, next->zone, next->hour_24 ? "true" : "false");
        error = store_replace_file(s, PREFS, text);
        if(error) goto done;
        clock_pref_t actual;
        if(load(s, &actual) || actual.revision != next->revision || strcmp(actual.zone, next->zone) ||
           actual.hour_24 != next->hour_24) {
            error = "CommitUncertain";
            goto done;
        }
    }
    error = NULL;
    if(project) {
        int fd = open("etc", O_DIRECTORY | O_RDONLY | O_CLOEXEC);
        if(fd < 0 || rename(name, "etc/timezone") || rename(link, "etc/localtime") || fsync(fd) || !matches(next->zone))
            error = "CommitUncertain";
        if(fd >= 0) close(fd);
    }
done:
    if(project) {
        unlink(name);
        unlink(link);
        rmdir(directory);
    }
    return error;
}

static void changed(GDBusConnection * bus, const char * epoch, guint revision)
{
    g_dbus_connection_emit_signal(bus, NULL, CLOCK_PATH, CLOCK_IFACE, "Changed", g_variant_new("(su)", epoch, revision),
                                  NULL);
}

void clock_reload(const store_t * s, GDBusConnection * bus, const char * epoch)
{
    clock_pref_t pref = {0};
    if(!load(s, &pref) && pref.revision && !s->readonly && apply(s, &pref, false))
        g_printerr("settingsd: saved time zone not applied\n");
    changed(bus, epoch, pref.revision);
}

const char * clock_handle(const store_t * s, const char * epoch, bool write, GDBusMethodInvocation * call)
{
    bool save = !strcmp(g_dbus_method_invocation_get_method_name(call), "SetClock");
    if(save && !write) return "AccessDenied";
    clock_pref_t current;
    const char * error = load(s, &current);
    if(error) return error;
    bool writable = write && !s->readonly && managed();
    if(save) {
        const char *expected, *zone;
        guint revision;
        gboolean format;
        g_variant_get(g_dbus_method_invocation_get_parameters(call), "(&su&sb)", &expected, &revision, &zone, &format);
        if(strcmp(expected, epoch) || revision != current.revision) return "Conflict";
        if(!writable || revision == UINT32_MAX) return "ReadOnly";
        if(!clock_zone(zone)) return "InvalidChange";
        bool persist      = !revision || strcmp(zone, current.zone) || format != current.hour_24;
        clock_pref_t next = {.zone = zone, .hour_24 = format, .revision = revision + persist};
        error             = apply(s, &next, persist);
        if(!error || !strcmp(error, "CommitUncertain"))
            changed(g_dbus_method_invocation_get_connection(call), epoch, next.revision);
        if(error) return error;
        current = next;
    }
    g_dbus_method_invocation_return_value(
        call, g_variant_new(CLOCK_REPLY, epoch, current.revision, current.zone, current.hour_24,
                            writable && current.revision != UINT32_MAX, matches(current.zone)));
    return NULL;
}
