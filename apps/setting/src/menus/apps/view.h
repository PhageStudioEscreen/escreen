#pragma once

#include "ui/radio.h"
void apps_size_text(char text[24], uint64_t kib);
void apps_detail_show(void);
void apps_progress_show(void);
bool apps_progress_update(void);
void apps_version_show(const app_record_t * app);
void apps_import_show(const settings_apps_t * s);
void apps_manage_show(const settings_apps_t * s);
void apps_version_confirm(const settings_apps_t * s, const app_record_t * app);
