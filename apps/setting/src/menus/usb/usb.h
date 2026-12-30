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

/* Confirmation targets must not alias the controls under the dialog. */
enum { USB_TOGGLE = 40, USB_ASK_CANCEL, USB_ASK_START, USB_RESTORE, USB_ACCEPT, USB_DISMISS };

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
    bool editing, timed_out, detail;
    bool toggle_focus, keep, invalid_input;
    int prompt;
    unsigned refresh_ms;
    const char * error;
    usb_network_t draft;
    usb_flow_t flow;
} settings_usb_t;

static inline bool usb_configuring(const settings_usb_t * u)
{
    return u->focus >= USB_WINDOWS;
}

extern const settings_controller_t usb_info_controller;
const char * usb_link_label(const usb_info_t * info);
const char * usb_protocol_label(const usb_info_t * info);
bool usb_managed(const settings_model_t * m);
bool usb_manage_select(settings_model_t * m, int index);
bool usb_manage_input(settings_model_t * m, settings_key_t key);
void usb_manage_apply(settings_model_t * m);
void usb_manage_test(settings_model_t * m);
bool usb_config_action(const settings_model_t * m, int id);
const char * usb_toggle_label(const settings_model_t * m);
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
