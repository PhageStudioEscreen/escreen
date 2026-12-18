#pragma once

#include "core/page.h"

static const settings_item_t timezone_option = {
    .key = KEY_LANGUAGE_TIMEZONE, .label = "时区", .kind = ITEM_CHOICE, .options = {"上海", "东京", "UTC"}};
