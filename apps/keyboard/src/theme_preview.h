#pragma once
#include "pgs_paths.h"
#include <stdint.h>
#include <sys/types.h>

enum { PREVIEW_WIDTH = 268, PREVIEW_HEIGHT = 120, THEME_CHARS = 32 };

typedef struct
{
    char name[THEME_CHARS * 4 + 1];
    char path[PGS_PATH_MAX];
    char cache[64];
    uint64_t stamp;
    unsigned source;
    bool cached;
} theme_entry_t;

typedef struct
{
    theme_entry_t * items;
    unsigned count, missing;
    char revision[20];
} theme_catalog_t;

typedef struct
{
    pid_t pid;
    FILE * file;
    uint32_t started;
    bool cancelled;
} theme_job_t;

void theme_catalog_read(theme_catalog_t * catalog);
bool theme_preview_read(const theme_entry_t * entry, uint8_t * bgra);
bool theme_preview_start(theme_job_t * job, const theme_entry_t * entry);
void theme_preview_cancel(theme_job_t * job);
typedef enum { PREVIEW_BUSY, PREVIEW_OK, PREVIEW_FAILED, PREVIEW_STORAGE, PREVIEW_CANCELLED } preview_result_t;
preview_result_t theme_preview_poll(theme_job_t * job, const theme_entry_t * entry);
int theme_preview_render(const char * config);
