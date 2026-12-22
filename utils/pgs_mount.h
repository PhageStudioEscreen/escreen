#pragma once
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>

uint64_t pgs_mount_id(int fd);
bool pgs_mount_matches(FILE * mounts, uint64_t id, unsigned major_no, unsigned minor_no);
bool pgs_userdata_mount(int fd);
