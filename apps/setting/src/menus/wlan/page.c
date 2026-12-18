#include "settings_model.h"

static const char * summary(const settings_model_t * m, char scratch[SETTINGS_SUMMARY_SIZE])
{
    (void)scratch;
    const wifi_snapshot_t * net = &m->wifi.state;
    if(!net->enabled) return "已关闭";
    return net->connected < 0 ? "未连接" : net->networks[net->connected].ssid;
}

static void init(settings_model_t * m)
{
    settings_wifi_init(&m->wifi, m->backend->wifi);
}

static void enter(settings_model_t * m)
{
    m->wifi.cursor = m->wifi.count ? 1 : 0;
}

static bool select_item(settings_model_t * m, int index)
{
    return settings_wifi_select(&m->wifi, index);
}

static bool input(settings_model_t * m, settings_key_t key)
{
    return settings_wifi_input(&m->wifi, key);
}

static bool tick(settings_model_t * m, uint32_t elapsed_ms)
{
    return settings_wifi_tick(&m->wifi, elapsed_ms);
}

static const settings_controller_t controller = {
    .init = init, .enter = enter, .select = select_item, .input = input, .tick = tick};

const settings_page_def_t wlan_page = {
    .title      = "WLAN",
    .icon       = "wlan",
    .summary    = summary,
    .controller = &controller,
};
