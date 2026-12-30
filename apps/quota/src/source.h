#pragma once

#include <stdbool.h>
#include <time.h>

enum { MAX_POINTS = 88, PERIODS = 6, MAX_BINS = 31 };
typedef struct
{
    int count, step;
    time_t stamp[MAX_POINTS];
    int left[MAX_POINTS];
    int bins[PERIODS][MAX_BINS], length[PERIODS];
} quota_trace_t;
const quota_trace_t * source_trace(int index);

typedef struct
{
    int left;
    int minutes;       /* 0 if not reported */
    time_t reset;      /* 0 if not reported */
    int level, eta;    /* severity 0..4 and estimated minutes to empty (0 = unknown) */
    int reserve;       /* percent to keep for later workdays */
    int speed[2];      /* points consumed in 30/60 minutes; -1 = not enough samples */
    int budget, spent; /* hundredths of one point; negative budget = unavailable */
} quota_window_t;

typedef enum {
    QUOTA_OK,
    QUOTA_LOADING,
    QUOTA_MISSING,
    QUOTA_LOGIN,
    QUOTA_OFFLINE,
    QUOTA_TIMEOUT,
    QUOTA_EMPTY,
    QUOTA_INVALID,
    QUOTA_STORAGE,
    QUOTA_EXPIRED,
    QUOTA_DENIED,
    QUOTA_BUSY,
    QUOTA_TLS,
    QUOTA_CLOCK,
    QUOTA_CLOCK_SKEW,
    QUOTA_CACHED,
    QUOTA_CA,
    QUOTA_HOSTNAME,
    QUOTA_USAGE_NETWORK,
    QUOTA_LOCAL,
    QUOTA_CODE,
    QUOTA_APPROVED
} quota_status_t;

typedef struct
{
    quota_status_t status;
    int count;
    quota_window_t windows[2];
    char plan[16]; /* optional display name from the latest response */
    char code[17]; /* only the short, user-facing code; never a token */
    int seconds;
    int alert;     /* 1-based window or 0 */
    int recovered; /* 1-based confirmed recovery, 0 = none */
    bool history_error;
    time_t cached_at;
    int network[2]; /* HTTP status or transport failure, for a manual check only */
} quota_result_t;

typedef enum { QUERY, PAIR, LOGOUT, CHECK_NETWORK } quota_action_t;

quota_status_t source_start(quota_action_t action);
bool source_poll(quota_result_t * result);
bool source_has_session(void);
void source_cancel(void);
