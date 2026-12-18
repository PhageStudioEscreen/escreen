#include "settings_model.h"
#include "layer/option.h"
#include "caps_lock/option.h"
#include "num_lock/option.h"
#include "macro/option.h"

const settings_page_def_t keyboard_keys_page = {
    .title = "按键状态",
    .items = {&layer_option, &caps_lock_option, &num_lock_option, &macro_option},
};
