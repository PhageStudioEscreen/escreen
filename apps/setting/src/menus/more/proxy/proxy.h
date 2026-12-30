#pragma once
#include "core/page.h"

enum { PROXY_SWITCH, PROXY_TYPE, PROXY_HOST, PROXY_PORT, PROXY_TEST, PROXY_SAVE, PROXY_ACTIONS };
enum { PROXY_CHOICE = 32, PROXY_RELOAD = 40 };
typedef enum { PROXY_IDLE, PROXY_READING, PROXY_SAVING, PROXY_TESTING } proxy_operation_t;
typedef enum { PROXY_FORM, PROXY_PICKER, PROXY_INPUT } proxy_panel_t;
typedef enum { PROXY_FRESH, PROXY_CONFLICT, PROXY_UNCERTAIN } proxy_recovery_t;
typedef enum { PROXY_UNTESTED, PROXY_SUCCESS, PROXY_FAILURE } proxy_result_t;

typedef struct
{
    pgs_proxy_snapshot_t base;
    pgs_proxy_config_t draft;
    pgs_proxy_job_t * job;
    proxy_operation_t operation;
    proxy_panel_t panel;
    proxy_recovery_t recovery;
    proxy_result_t result;
    uint32_t elapsed_ms;
    int focus, choice, confirm, watch;
    bool known, saved, watching;
    const char * notice;
    const char * failure;
} settings_proxy_t;

extern const settings_controller_t proxy_controller;
const char * proxy_type_name(pgs_proxy_type_t type);
const char * proxy_summary(const settings_proxy_t * p);
const char * proxy_error(const char * result);
bool proxy_dirty(const settings_proxy_t * p);
bool proxy_selectable(const settings_proxy_t * p, int id);
const char * proxy_submit(settings_model_t * m, const char * text);
void proxy_read(settings_model_t * m);
void proxy_close(settings_model_t * m);
bool proxy_tick(settings_model_t * m, uint32_t elapsed);
