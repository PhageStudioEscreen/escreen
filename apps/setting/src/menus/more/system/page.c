#include "settings_model.h"
#include "update/option.h"
#include "reset/option.h"
#include "diagnostics/option.h"
#include "restart/option.h"

const settings_page_def_t more_system_page = {
    .title = "系统管理",
    .items = {&update_option, &reset_option, &diagnostics_option, &restart_option},
};
