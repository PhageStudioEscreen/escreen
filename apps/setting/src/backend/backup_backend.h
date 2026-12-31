#pragma once
#include <stdbool.h>
#include <stdint.h>

enum { BK_ROWS = 20, BK_GROUPS = 16, BK_ITEMS = 128, BK_TRUST = 16 };
typedef enum {
    BK_IDLE,
    BK_LIST,
    BK_VERIFY,
    BK_PREVIEW,
    BK_CREATE,
    BK_SAVE,
    BK_LOCK,
    BK_DELETE,
    BK_QUEUE,
    BK_CANCEL
} backup_op_t;
typedef struct
{
    char id[30], name[193], kind[10];
    uint64_t created, bytes;
    bool locked, damaged;
} backup_record_t;
typedef struct
{
    bool enabled;
    int minute, keep, days;
    char token[65], next[12];
    uint64_t success;
    const char * result;
} backup_schedule_t;
typedef struct
{
    char id[65], fingerprint[65], scope[512];
} backup_grant_t;
typedef struct
{
    char key[288];
    int bytes;
} backup_item_t;
typedef struct
{
    struct package_log * job;
    backup_op_t op;
    const char * error;
    backup_schedule_t schedule;
    backup_record_t records[BK_ROWS];
    int count, selected;
    bool more, queued, invalid;
    uint64_t free_bytes;
    char before[30], pending[30], groups[BK_GROUPS][32];
    const char * restore;
    int group_count;
    bool include[BK_GROUPS];
    backup_item_t items[BK_ITEMS];
    int item_count, index;
    bool same, replace;
    char token[65];
    backup_grant_t grants[BK_TRUST];
    int grant_count;
} backup_data_t;
typedef struct
{
    bool (*start)(backup_data_t *);
    bool (*poll)(backup_data_t *);
    void (*close)(backup_data_t *);
} backup_backend_t;
extern const backup_backend_t backup_provider;
