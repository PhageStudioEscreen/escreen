#pragma once

#include "backend/ipv4_config.h"
#include "backend/usb_info.h"
#include <stdint.h>

typedef enum { USB_RNDIS, USB_ECM } usb_mode_t;
typedef struct
{
    usb_mode_t mode;
    ipv4_values_t value; /* Screen address; the computer is the gateway. */
} usb_network_t;

typedef struct
{
    bool enabled, adb, mtp, share;
    usb_network_t network;
} usb_profile_t;

typedef enum { USB_BEGIN, USB_KEEP, USB_CANCEL, USB_PROBE } usb_command_t;
typedef enum { USB_IDLE, USB_APPLYING, USB_TRYING, USB_TESTING, USB_REPORT } usb_phase_t;
typedef enum { USB_REACHABLE, USB_NO_LINK, USB_NO_GATEWAY, USB_NO_DNS, USB_NO_INTERNET, USB_TIMEOUT } usb_result_t;

enum { USB_TRIAL_MS = 30000 };
typedef struct
{
    usb_phase_t phase;
    usb_profile_t candidate;
    uint32_t remaining_ms, revision;
    bool available, rebind, saved, failed, reset_draft;
    const char * notice;
    usb_result_t result;
} usb_control_t;
