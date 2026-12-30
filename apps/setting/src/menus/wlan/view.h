#pragma once

#include "ui/radio.h"

void wifi_scan_create(lv_obj_t * root);
void wifi_scan_reset(void);
void wifi_scan_show(bool scan);
void wifi_power_show(void);
void wifi_local_show(void);
void wifi_show_networks(void);
void wifi_show_network_details(void);
void wifi_ip_feedback(bool invalid);
void wifi_ip_mode_show(const wifi_ip_editor_t * e);
void wifi_ip_save_show(const wifi_ip_editor_t * e);
void wifi_show_ip_settings(void);
void wifi_password_feedback(bool invalid);
void wifi_show_password(void);
bool wifi_progress_update(void);
void wifi_progress_show(void);
