#pragma once
#include "backend/apps_backend.h"

/* argv is copied before returning. Non-NULL input captures JSON stdout ("" sends EOF); NULL will
 * collect a bounded diagnostic from stderr. The returned text lives until
 * package_release. Results: pending 0, success 1, command failed -1,
 * timeout -2, command missing -3, transport failure -4. */
struct package_log * package_run(char * const argv[], const char * input, bool writing);
int package_result(struct package_log * log, bool cancel, const char ** text);
void package_release(struct package_log ** log);

bool deploy_start(app_catalog_t * catalog, package_job_t job, int index);
int deploy_poll(app_catalog_t * catalog, bool cancel);
void deploy_release(app_catalog_t * catalog);
