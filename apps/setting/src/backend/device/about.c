#include "backend/device/about.h"
#include "backend/common/storage.h"
#include <stdio.h>
#include <glib.h>
#include <sys/utsname.h>

/* Device-tree properties may be NUL lists; procfs sizes are not lengths. */
static size_t property(const char * path, char * buf, size_t capacity)
{
#ifdef SETTINGS_TEST
    const char * root = g_getenv("PGS_TEST_ROOT");
    if(!root || !*root) return 0;
    g_autofree char * marker = g_build_filename(root, ".fixture", NULL);
    if(!g_file_test(marker, G_FILE_TEST_IS_REGULAR)) return 0;
    g_autofree char * fixture = g_build_filename(root, path, NULL);
    path                      = fixture;
#endif
    FILE * f = fopen(path, "rb");
    if(!f) return 0;
    size_t n = fread(buf, 1, capacity, f);
    if(n == capacity || ferror(f) || !feof(f)) n = 0;
    fclose(f);
    return n;
}

static bool valid_text(const char * s, size_t n)
{
    if(!n || !g_utf8_validate(s, n, NULL)) return false;
    for(const char * p = s; p < s + n; p = g_utf8_next_char(p))
        if(g_unichar_iscntrl(g_utf8_get_char(p))) return false;
    return true;
}

void device_read_info(platform_info_t * info)
{
    *info = (platform_info_t){0};
    char buf[512];
    size_t n = property("/proc/device-tree/model", buf, sizeof(info->model));
    if(n && buf[n - 1] == 0 && valid_text(buf, n - 1)) {
        n--;
        memcpy(info->model, buf, n);
        bool known =
            !strcmp(info->model, "PhageStudio EScreen 1.91") || !strcmp(info->model, "PhageStudio EScreen 2.29");
        const char * short_name = known ? info->model + strlen("PhageStudio ") : info->model;
        if(strlen(short_name) < sizeof(info->label)) strcpy(info->label, short_name);
    }
    n = property("/proc/device-tree/compatible", buf, sizeof(buf));
    if(n && !buf[n - 1]) {
        bool match = false;
        for(size_t i = 0; i < n;) {
            size_t length = strlen(buf + i);
            if(!valid_text(buf + i, length)) {
                match = false;
                break;
            }
            if(!strcmp(buf + i, "rockchip,rk3506")) match = true;
            i += length + 1;
        }
        if(match) strcpy(info->soc, "RK3506");
    }
    /* MemTotal is the first line on Linux. Read a bounded full sample,
     * never add reserved memory, buffers or swap. */
    g_autofree char * memory = g_malloc0(16384);
    n                        = property("/proc/meminfo", memory, 16383);
    if(n && !memchr(memory, 0, n)) {
        for(char * line = memory; line && *line;) {
            char * end = strchr(line, '\n');
            if(end) *end++ = 0;
            if(g_str_has_prefix(line, "MemTotal:")) {
                char * digits = line + 9;
                while(*digits == ' ' || *digits == '\t') digits++;
                char * unit;
                errno       = 0;
                guint64 kib = g_ascii_strtoull(digits, &unit, 10);
                if(info->memory[0]) {
                    info->memory[0] = 0; /* Multiple MemTotal records are ambiguous. */
                    break;
                }
                if(g_ascii_isdigit(*digits) && !errno && kib >= 1024 && kib <= UINT64_MAX / 1024 &&
                   !strcmp(unit, " kB"))
                    snprintf(info->memory, sizeof(info->memory), "%" G_GUINT64_FORMAT " MiB", (kib + 512) / 1024);
                else
                    break;
            }
            line = end;
        }
    }
#ifdef SETTINGS_TEST
    n = property("/proc/sys/kernel/osrelease", buf, sizeof(info->kernel));
    if(n && buf[n - 1] == '\n') n--;
    if(valid_text(buf, n)) memcpy(info->kernel, buf, n);
#else
    struct utsname system;
    if(!uname(&system) && valid_text(system.release, strlen(system.release)))
        g_strlcpy(info->kernel, system.release, sizeof(info->kernel));
#endif
    platform_read_partitions(info->partitions);
}
