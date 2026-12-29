#include <glib.h>
#include "pgs_paths.h"

/* Only an installed, runnable bundle may be resumed. Never interpret a
 * preference as an executable path or as a command line. */
char * boot_target(void)
{
    if(!pgs_paths_init("menu")) return NULL;
    g_autofree char * text = pgs_read_config(pgs_paths());
    if(!text) text = read_text_file(pgs_paths()->defaults);
    if(!text) return NULL;
    cJSON * config  = cJSON_ParseWithOpts(text, NULL, true);
    const char * id = cJSON_GetStringValue(cJSON_GetObjectItemCaseSensitive(config, "current"));
    char * result   = NULL;
    if(id && (g_ascii_isalpha(*id) || *id == '_') && strcmp(id, "menu")) {
        pgs_app_paths_t paths;
        cJSON * info        = pgs_load_manifest(&paths, pgs_share_dir(), id);
        const char * actual = cJSON_GetStringValue(cJSON_GetObjectItemCaseSensitive(info, "id"));
        if(actual && !strcmp(actual, id) && paths.runtime_available) result = g_strdup(id);
        cJSON_Delete(info);
    }
    cJSON_Delete(config);
    return result;
}
