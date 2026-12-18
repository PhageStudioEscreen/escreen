#pragma once

#include "backend/ipv4_config.h"

/* Confirm one field without requiring a complete subnet change yet.
 * Both functions return a user-visible error, or NULL on success. */
const char * ipv4_set_field(ipv4_values_t values, int field, const char * text);
const char * ipv4_validate_static(const ipv4_values_t values, int * invalid_field);
