#pragma once
#include "core/page.h"

enum { CLOCK_LANGUAGE, CLOCK_NETWORK, CLOCK_ZONE, CLOCK_FORMAT, CLOCK_CHOICE = 20 };
typedef enum { CLOCK_IDLE, CLOCK_LOADING, CLOCK_WRITING, CLOCK_VERIFYING } clock_operation_t;
typedef enum { CLOCK_NORMAL, CLOCK_CONFLICT, CLOCK_UNCERTAIN, CLOCK_NOT_APPLIED } clock_check_t;
typedef struct
{
    bool detail, twelve, known;
    int64_t instant;
    uint32_t elapsed, notice_ms;
    clock_job_t * job;
    clock_operation_t operation;
    clock_check_t check;
    pgs_clock_snapshot_t base;
    /* Only the field being edited is replayed against a fresh snapshot. */
    int edit;
    unsigned zone;
    bool draft_hour_24;
    const char * notice;
} clock_page_t;

extern const settings_controller_t clock_controller;
extern const unsigned clock_order[ZONE_COUNT];
const char * clock_language(const clock_info_t * info);
const char * clock_zone_name(unsigned zone);
const char * clock_process(const clock_info_t * info);
bool clock_text(const clock_info_t * info, unsigned zone, int64_t instant, bool twelve, char text[40]);
unsigned clock_effective(const settings_model_t * m);
bool clock_writable(const settings_model_t * m);
void clock_reload(settings_model_t * m);
void clock_commit(settings_model_t * m);
void clock_close(settings_model_t * m);
bool clock_poll(settings_model_t * m, uint32_t elapsed);
const char * clock_notice(const settings_model_t * m);
