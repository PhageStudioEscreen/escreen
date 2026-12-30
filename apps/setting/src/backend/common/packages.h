#pragma once
#include "backend/apps_backend.h"

bool packages_version(const char * value);
void packages_release(app_catalog_t * catalog);
bool packages_load(app_catalog_t * catalog, const char * share);
bool packages_start(app_catalog_t * catalog, package_job_t job, int index);
int packages_poll(app_catalog_t * catalog, bool cancel);

extern const apps_backend_t platform_apps_backend;
