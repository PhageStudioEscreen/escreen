#include "settings_model.h"

const char * wifi_status_text(const wifi_snapshot_t * net)
{
    switch(net->observation.status) {
        case WLAN_PROBING: return "正在检测无线网卡";
        case WLAN_ABSENT: return "未检测到无线网卡";
        case WLAN_MULTIPLE: return "检测到多个无线接口";
        case WLAN_BLOCKED: return net->observation.radio == RADIO_HARD_BLOCK ? "无线已被硬件禁用" : "无线已被系统禁用";
        case WLAN_NO_CONTROL: return "无线服务未就绪";
        case WLAN_UNAVAILABLE: return "无法读取无线状态";
        case WLAN_DISABLED: return "无线接口已关闭";
        case WLAN_READY:
            if(net->connected < 0) return "未连接";
            return *net->observation.address ? "已连接 WLAN" : "已关联 · 暂无 IPv4";
        default: return net->enabled ? "已开启" : "已关闭";
    }
}

static const char * summary(const settings_model_t * m, char scratch[SETTINGS_SUMMARY_SIZE])
{
    (void)scratch;
    const wifi_snapshot_t * net = &m->wifi.state;
    if(net->observation.status != WLAN_INTERACTIVE && net->connected < 0) return wifi_status_text(net);
    if(!net->enabled) return "已关闭";
    return net->connected < 0 ? "未连接" : net->networks[net->connected].ssid;
}

static void init(settings_model_t * m)
{
    settings_wifi_init(&m->wifi, m->backend->wifi);
}

static void enter(settings_model_t * m)
{
    m->wifi.local         = (wifi_local_t){0};
    m->wifi.cursor        = m->wifi.count ? 1 : 0;
    m->wifi.scan_on_ready = true;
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
    settings_wifi_t * w = &m->wifi;
    bool update         = settings_wifi_tick(w, elapsed_ms);
    if(w->scan_on_ready && w->state.observation.status != WLAN_PROBING) {
        w->scan_on_ready = false;
        if(w->state.observation.managed && w->state.enabled && !w->details && !w->local.open && !w->state.failure &&
           w->state.flow.op == WIFI_IDLE)
            return settings_wifi_input(w, NAV_SCAN);
    }
    return update;
}

static const settings_controller_t controller = {
    .init = init, .enter = enter, .select = select_item, .input = input, .tick = tick};

const settings_page_def_t wlan_page = {
    .title      = "WLAN",
    .icon       = "wlan",
    .summary    = summary,
    .controller = &controller,
};
