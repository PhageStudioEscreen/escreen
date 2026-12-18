#pragma once

#include "backend/settings_backend.h"

void mock_ping_usb(settings_data_t * data, const usb_network_t * config);
bool mock_poll_usb_ping(settings_data_t * data, uint32_t elapsed_ms);
void mock_ping_wifi(network_ping_t * probe);
void mock_ping_cancel(network_ping_t * probe);
bool mock_ping_poll(network_ping_t * probe);
