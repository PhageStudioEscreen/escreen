#include "settings_model.h"
#include "about/option.h"
#include "language/option.h"
#include "storage/option.h"
#include "system/option.h"

static const char * summary(const settings_model_t * m, char scratch[SETTINGS_SUMMARY_SIZE])
{
    (void)scratch;
    return settings_text(m, KEY_MORE_ABOUT);
}

static void resolve(const settings_model_t * m, settings_item_t * item)
{
    if(item->target == PAGE_PROXY) item->options[0] = proxy_summary(&m->proxy);
    if(item->target == PAGE_LANGUAGE)
        item->options[0] = m->data.clock.mode ? clock_language(&m->data.clock)
                                              : settings_choice(m, PAGE_LANGUAGE, KEY_LANGUAGE_LOCALE);
}

/* Keep the established storage (2) and system (3) IDs. */
static const settings_item_t proxy_option  = {.kind = ITEM_LINK, .target = PAGE_PROXY};
static const settings_item_t backup_option = {.kind = ITEM_LINK, .target = PAGE_BACKUP, .options = {"机内备份"}};
static const settings_item_t ota_option    = {.kind = ITEM_LINK, .target = PAGE_OTA, .options = {"联网检查"}};
static const uint8_t order[]               = {0, 1, 4, 2, 6, 5, 3};

const settings_page_def_t more_page = {
    .title     = "更多设置",
    .icon      = "general",
    .list_rows = sizeof(order) / sizeof(order[0]),
    .order     = order,
    .summary   = summary,
    .resolve   = resolve,
    .items     = {&about_option, &language_option, &storage_option, &system_option, &proxy_option, &backup_option,
                  &ota_option},
};
