#include "preferences.h"
#include "pgs_paths.h"
#include <assert.h>
#include <stdlib.h>
#include <string.h>

/* No device or user data access. Simulate an old config and a failed save. */
static char config[512] = "{\"sound\":false}";
static bool writable    = true;

const pgs_app_paths_t * pgs_paths(void)
{
    return NULL;
}

char * pgs_read_config(const pgs_app_paths_t * paths)
{
    (void)paths;
    return strdup(config);
}

bool pgs_write_config(const pgs_app_paths_t * paths, const char * text)
{
    (void)paths;
    if(!writable) return false;
    assert(strlen(text) < sizeof(config));
    strcpy(config, text);
    return true;
}

int main(void)
{
    const time_t monday = 1704038400; /* 2024-01-01 00:00 in UTC+8 */
    assert(prefs_saturday(monday) == 1);
    assert(prefs_saturday(monday + 604799) == 1);
    assert(prefs_saturday(monday + 604800) == 2);
    assert(prefs_saturday(monday + 1209600) == 1);
    prefs_load();
    quota_prefs_t p = *prefs_get();
    assert(!p.sound && p.recovery && p.days == 31 && !p.quiet[0] && !p.quiet[1]);
    assert(!prefs_quiet(&p, monday));
    p.quiet[0] = p.quiet[1] = true;
    p.sound                 = true;
    p.recovery              = false;
    p.saturday              = 2;
    assert(prefs_save(&p));
    prefs_load();
    p = *prefs_get();
    assert(p.sound && !p.recovery && p.saturday == 2);
    for(int i = 0; i < 1440; i++) {
        bool expected = (i >= 720 && i < 840) || i >= 1320 || i < 480;
        assert(prefs_quiet(&p, monday + 60 * i) == expected);
        assert(prefs_quiet(&p, monday + 60 * i + 59) == expected);
    }
    p.from[1] = p.to[1];
    assert(!prefs_save(&p));
    p      = *prefs_get();
    p.days = p.saturday = 0;
    assert(!prefs_save(&p));
    p         = *prefs_get();
    p.work[0] = p.work[1];
    assert(!prefs_save(&p));
    writable = false;
    p        = *prefs_get();
    p.sound  = false;
    assert(!prefs_save(&p) && prefs_get()->sound);
    strcpy(config, "{invalid}");
    prefs_load();
    assert(prefs_get()->work[0] == 540 && prefs_get()->work[1] == 1080);
    return 0;
}
