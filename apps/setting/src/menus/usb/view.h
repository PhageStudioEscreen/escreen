#pragma once

#include "ui/radio.h"

enum { USB_COL_LEFT = 122, USB_COL_RIGHT = 326, USB_COL_WIDTH = 198, USB_BUTTON_H = 33, USB_BUTTON_Y = 134 };

void usb_info_show(void);
void usb_management_show(void);
void usb_detail_actions(void);
bool usb_trial_refresh(void);
void usb_address_show(const char * label);
bool usb_text_key(uint32_t key);
void usb_address_feedback(const char * error);
void usb_config_show(void);
void usb_mode_show(const settings_usb_t * u);
void usb_actions_show(void);
void usb_edit_feedback(const char * error);
void usb_network_status_show(void);
void usb_progress_show(void);
bool usb_progress_update(void);
