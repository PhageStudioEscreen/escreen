#pragma once

#include "core/network_form.h"

/* The four editor rows are pairs, starting with the two host platforms. */
enum {
    USB_POWER,
    USB_DEBUG,
    USB_TRANSFER,
    USB_SHARE,
    USB_CONFIG,
    USB_WINDOWS,
    USB_MAC_LINUX,
    USB_ADDRESS,
    USB_GATEWAY = USB_ADDRESS + IP_ROUTER,
    USB_MASK    = USB_ADDRESS + IP_MASK,
    USB_DNS     = USB_ADDRESS + IP_DNS,
    USB_SAVE    = USB_ADDRESS + IP_FIELDS,
    USB_TEST
};

typedef enum { USB_STOP, USB_ENUMERATE, USB_CONNECT, USB_APPLY, USB_CHECK, USB_STEP_COUNT } usb_step_t;

typedef struct
{
    usb_step_t steps[USB_STEP_COUNT];
    unsigned count, step;
    uint32_t elapsed_ms, duration_ms;
    bool test_only;
} usb_flow_t;

typedef struct
{
    int focus, return_focus, confirm;
    bool editing, timed_out;
    const char * error;
    usb_network_t draft;
    usb_flow_t flow;
} settings_usb_t;

static inline bool usb_configuring(const settings_usb_t * u)
{
    return u->focus >= USB_WINDOWS;
}

bool usb_enabled(const settings_model_t * m);
bool usb_network_enabled(const settings_model_t * m);
bool usb_can_configure(const settings_model_t * m);
const char * usb_protocol(usb_mode_t mode);
const char * usb_platform(usb_mode_t mode);
void usb_config_input(settings_model_t * m, settings_key_t key);
bool usb_submit_ip(settings_usb_t * u, const char * text);
bool usb_config_dirty(const settings_model_t * m);
bool usb_test_enabled(const settings_model_t * m);
void usb_test_reset(settings_model_t * m);
void usb_progress_start(settings_model_t * m, bool test_only);
void usb_progress_back(settings_model_t * m);
bool usb_progress_tick(settings_model_t * m, uint32_t elapsed_ms);
