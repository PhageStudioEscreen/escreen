#include "settings_model.h"

/* The two action buttons are not tile options. */
static const settings_item_t fields[] = {
    [PROXY_SWITCH] = {.kind = ITEM_INFO, .label = "使用代理"},
    [PROXY_TYPE]   = {.kind = ITEM_INFO, .label = "代理类型"},
    [PROXY_HOST]   = {.kind = ITEM_INFO, .label = "服务器地址"},
    [PROXY_PORT]   = {.kind = ITEM_INFO, .label = "端口"},
};
const settings_page_def_t more_proxy_page = {
    .title = "网络代理", .items = {&fields[0], &fields[1], &fields[2], &fields[3]}, .controller = &proxy_controller};
