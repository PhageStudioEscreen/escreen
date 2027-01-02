#pragma once
#include <stdint.h>
#include <stdbool.h>
typedef enum {
    OTA_IDLE,
    OTA_CHECKING,
    OTA_AVAILABLE,
    OTA_DOWNLOADING,
    OTA_VERIFYING,
    OTA_VERIFIED,
    OTA_CURRENT,
    OTA_WITHDRAWN,
    OTA_REBOOTING,
    OTA_ERROR
} ota_phase_t;
typedef enum { OTA_STATUS, OTA_CHECK, OTA_DOWNLOAD, OTA_INSTALL, OTA_RELEASE } ota_op_t;

typedef struct
{
    struct package_log * job;
    ota_phase_t phase;
    char current[24], version[24], notes[641], token[65];
    char previous[24], cleanup_token[65];
    uint32_t total, done, speed;
    uint32_t free_mib, required_mib, missing_mib, reclaim_mib, retry_after;
    bool boot, installable, cleaned;
    const char * error;
} ota_data_t;
typedef struct
{
    bool (*start)(ota_data_t *, ota_op_t);
    bool (*poll)(ota_data_t *);
    void (*close)(ota_data_t *);
} ota_backend_t;
extern const ota_backend_t ota_provider;
