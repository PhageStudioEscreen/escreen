#include "backend/clock_info.h"
#include "pgs_paths.h"

#include <glib.h>
#include <errno.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/timex.h>

static clock_language_t desktop_language(const char * config)
{
    if(!config) return LANGUAGE_UNKNOWN;
    cJSON * root            = cJSON_ParseWithOpts(config, NULL, true);
    const cJSON * language  = cJSON_GetObjectItemCaseSensitive(root, "language");
    clock_language_t result = LANGUAGE_UNKNOWN;
    if(cJSON_IsObject(root) && cJSON_IsString(language)) {
        if(!strcmp(language->valuestring, "zh-cn")) result = LANGUAGE_ZH;
        if(!strcmp(language->valuestring, "en")) result = LANGUAGE_EN;
    }
    cJSON_Delete(root);
    return result;
}

static observation_t ntp_service(const char * root)
{
    g_autofree char * file  = g_build_filename(root, "var/run/ntpd.pid", NULL);
    g_autofree char * text  = NULL;
    g_autoptr(GError) error = NULL;
    if(!g_file_get_contents(file, &text, NULL, &error))
        return g_error_matches(error, G_FILE_ERROR, G_FILE_ERROR_NOENT) ? OBS_NO : OBS_UNKNOWN;
    g_strstrip(text);
    if(!*text || strlen(text) > 10 || strspn(text, "0123456789") != strlen(text) || text[0] == '0') return OBS_UNKNOWN;
    g_autofree char * path = g_build_filename(root, "proc", text, "comm", NULL);
    g_autofree char * name = NULL;
    if(!g_file_get_contents(path, &name, NULL, &error))
        return g_error_matches(error, G_FILE_ERROR, G_FILE_ERROR_NOENT) ? OBS_NO : OBS_UNKNOWN;
    return !strcmp(g_strstrip(name), "ntpd") ? OBS_YES : OBS_NO;
}

static observation_t rtc_present(const char * root)
{
    g_autofree char * path = g_build_filename(root, "sys/class/rtc", NULL);
    g_autoptr(GDir) dir    = g_dir_open(path, 0, NULL);
    if(!dir) return OBS_UNKNOWN;
    const char * name;
    while((name = g_dir_read_name(dir))) {
        if(g_str_has_prefix(name, "rtc") && name[3] && strspn(name + 3, "0123456789") == strlen(name + 3))
            return OBS_YES;
    }
    return OBS_NO;
}

/* Resolve only installed, known zones. Do not change TZ or the system clock.
 * The current zone is identified by the effective localtime file, not by
 * the simulator's first choice or by a matching numeric UTC offset. */
void clock_observe(clock_info_t * out, const char * root, const char * config, int64_t instant)
{
    *out                    = (clock_info_t){.mode       = CLOCK_OBSERVED,
                                             .local_zone = ZONE_UNKNOWN,
                                             .desktop    = desktop_language(config),
                                             .ntpd       = ntp_service(root),
                                             .rtc        = rtc_present(root)};
    g_autofree char * local = g_build_filename(root, "etc/localtime", NULL);
    struct stat current;
    bool known = !stat(local, &current) && S_ISREG(current.st_mode);
    for(unsigned i = 0; i < ZONE_COUNT; i++) {
        g_autofree char * path = g_build_filename(root, "usr/share/zoneinfo", clock_zone_id(i), NULL);
        struct stat st;
        if(stat(path, &st) || !S_ISREG(st.st_mode) || st.st_size < 44) continue;
        g_autoptr(GTimeZone) zone = g_time_zone_new_identifier(path);
        if(!zone) continue;
        int interval = g_time_zone_find_interval(zone, G_TIME_TYPE_UNIVERSAL, instant);
        if(interval < 0) continue;
        out->available[i] = true;
        out->offset[i]    = g_time_zone_get_offset(zone, interval);
        if(known && current.st_dev == st.st_dev && current.st_ino == st.st_ino) out->local_zone = i;
    }
}

void device_clock_read(clock_info_t * out)
{
    g_autofree pgs_app_paths_t * menu = g_new0(pgs_app_paths_t, 1);
    cJSON * info                      = pgs_load_manifest(menu, pgs_share_dir(), "menu");
    char * config                     = info ? pgs_read_config(menu) : NULL;
    bool factory                      = info && !config && errno == ENOENT;
    if(factory) config = read_text_file(menu->defaults);
    clock_observe(out, "/", config, g_get_real_time() / G_USEC_PER_SEC);
    out->factory = factory;
    free(config);
    cJSON_Delete(info);
    /* modes == 0 is a query. This is kernel status, not proof of an NTP peer. */
    struct timex status = {0};
    int state           = adjtimex(&status);
    if(state >= 0) out->kernel_sync = state == TIME_ERROR || (status.status & STA_UNSYNC) ? OBS_NO : OBS_YES;
}
