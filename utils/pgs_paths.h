#pragma once

#include <stdbool.h>
#include <stdio.h>
#include "cJSON.h"

/* Layout shared by the launcher, applications and headless settings catalog.
 * dir and meta coincide on the device. Only source previews have a base/. */
enum { PGS_PATH_MAX = 768 };
typedef struct
{
    char dir[PGS_PATH_MAX], meta[PGS_PATH_MAX];
    char data[PGS_PATH_MAX], config[PGS_PATH_MAX], defaults[PGS_PATH_MAX], hardware[PGS_PATH_MAX];
    bool source, runtime_available;
} pgs_app_paths_t;

const char * pgs_share_dir(void);
const char * pgs_data_dir(void);
bool pgs_path_join(char dest[PGS_PATH_MAX], const char * root, const char * relative);
/* Catalog reads never create user state. The caller owns the returned manifest. */
cJSON * pgs_load_manifest(pgs_app_paths_t * paths, const char * share, const char * id);
/* Only starting the app seeds a missing configuration from paths.defaults. */
bool pgs_paths_init(const char * id);
const pgs_app_paths_t * pgs_paths(void);

char * read_text_file(const char * path);
/* These never write into the package, including when private storage is unavailable. */
char * pgs_read_config(const pgs_app_paths_t * paths);
bool pgs_write_config(const pgs_app_paths_t * paths, const char * text);
bool pgs_can_clear_config(const pgs_app_paths_t * paths);
bool pgs_clear_config(const pgs_app_paths_t * paths);
bool pgs_data_exists(const char * dir); /* ENOENT: no data yet, other errors: unknown */
char * pgs_read_data(const char * relative);
bool pgs_write_data(const char * relative, const void * bytes, size_t size);
bool pgs_data_file(char dest[PGS_PATH_MAX], const char * relative);
FILE * pgs_open_log(const char * name);

/* Remember a bundled or imported theme/ROM without baking in the install prefix. */
bool pgs_save_selection(const char * path);
const char * pgs_load_selection(char dest[PGS_PATH_MAX]);
