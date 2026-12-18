#include "settings_model.h"
#include "current/option.h"
#include "bluetooth/option.h"
#include "wireless/option.h"
#include "screen/option.h"

const settings_page_def_t keyboard_output_page = {
    .title = "输出通道",
    .items = {&current_option, &bluetooth_option, &wireless_option, &screen_option},
};
