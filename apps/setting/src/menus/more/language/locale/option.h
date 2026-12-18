#pragma once

#include "core/page.h"

static const settings_item_t locale_option = {
    .key = KEY_LANGUAGE_LOCALE, .label = "语言", .kind = ITEM_CHOICE, .options = {"简体中文", "English"}};
