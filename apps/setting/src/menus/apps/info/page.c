#include "settings_model.h"
#include "name/option.h"
#include "version/option.h"
#include "source/option.h"
#include "author/option.h"

const settings_page_def_t apps_info_page = {
    .title = "应用信息",
    .items = {&name_option, &version_option, &source_option, &author_option},
};
