#pragma once
#include "backend/settings_backend.h"

const char * mock_usb_load(usb_profile_t * profile, uint32_t * revision);
const char * mock_usb_save(const usb_profile_t * candidate, uint32_t * revision);
void mock_usb_init(settings_data_t * data, const char * mode);
void mock_usb_command(settings_data_t * data, usb_command_t command, const usb_profile_t * candidate);
bool mock_usb_tick(settings_data_t * data, uint32_t elapsed);
