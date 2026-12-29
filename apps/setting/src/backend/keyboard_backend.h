#pragma once

#include <stdbool.h>
#include <stdint.h>

typedef enum { KBD_UNAVAILABLE, KBD_NO_INTERFACE, KBD_NOT_ENUMERATED, KBD_ENUMERATED, KBD_AMBIGUOUS } keyboard_state_t;
enum { KBD_RX, KBD_TX, KBD_DIRECTIONS };
enum { KBD_STANDARD, KBD_NKRO, KBD_MOUSE, KBD_MEDIA, KBD_SYSTEM, KBD_GAMEPAD, KBD_VIA, KBD_ESCREEN, KBD_CAPS };
enum { KBD_ERRORS, KBD_TIMEOUTS, KBD_REENUMERATIONS, KBD_COUNTERS };

typedef struct
{
    uint16_t bytes[KBD_DIRECTIONS]; /* Includes the ID, never the UART envelope. */
    bool numbered[KBD_DIRECTIONS];
    bool supported[KBD_CAPS];
    bool known;
    bool monitor_input, query_v1;
} keyboard_reports_t;

typedef struct
{
    keyboard_state_t state;
    uint32_t baudrate;
    uint16_t vendor, product, version, hid_version, escreen_version;
    bool has_version, has_escreen_version, simulated;
    char name[128], port[32], hidraw[24], uart[16], instance[32];
    keyboard_reports_t reports;
    uint64_t hid_inode, raw_inode;
    uint32_t descriptor_tag;
    uint64_t counts[KBD_COUNTERS];
    bool count_valid[KBD_COUNTERS];
} keyboard_info_t;
