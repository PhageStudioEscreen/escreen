#include "settings_model.h"
#include "helloworld/option.h"
#include "keyboard/option.h"
#include "settings/option.h"
#include "menu/option.h"

const settings_page_def_t apps_visibility_page = {
    .title = "应用显隐",
    .items = {&helloworld_option, &keyboard_option, &settings_option, &menu_option},
};
