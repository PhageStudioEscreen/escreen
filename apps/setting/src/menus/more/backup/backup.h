#pragma once
#include "core/page.h"
#include "backend/backup_backend.h"

typedef enum { BK_HOME, BK_PICK, BK_HISTORY, BK_DETAIL, BK_PLAN, BK_DAYS, BK_CONFIRM, BK_FAILED } backup_panel_t;
typedef struct
{
    backup_data_t * data;
    backup_panel_t panel, parent;
    backup_op_t confirm;
    int focus, previous, grant;
    backup_schedule_t draft;
    const char * notice;
} settings_backup_t;
void backup_close(settings_model_t * m);
int backup_rows(const settings_backup_t * s);
const char * backup_label(const char * key);
