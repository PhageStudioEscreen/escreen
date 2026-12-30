#include "settings_model.h"

const char * usb_link_label(const usb_info_t * info)
{
    switch(info->mode) {
        case USB_READING: return "正在读取";
        case USB_NO_UDC: return "未检测到控制器";
        case USB_UNBOUND: return "未绑定控制器";
        case USB_AMBIGUOUS: return "存在多个 USB 配置";
        case USB_OBSERVED: break;
        default: return "无法读取 USB 状态";
    }
    switch(info->link) {
        case USB_CONFIGURED: return "已连接电脑";
        case USB_DETACHED: return "未连接";
        case USB_SUSPENDED: return "已挂起";
        case USB_ENUMERATING: return "正在识别";
        default: return "连接状态未知";
    }
}

const char * usb_protocol_label(const usb_info_t * info)
{
    switch(info->network) {
        case USB_NET_RNDIS: return "RNDIS";
        case USB_NET_ECM: return "ECM";
        case USB_NET_MULTIPLE: return "多个网络功能";
        default: return "未配置";
    }
}

static settings_item_t item(const settings_model_t * m, int row)
{
    static const char * const labels[] = {"设备连接", "USB 调试", "文件传输", "USB 网络"};
    const usb_info_t * s               = &m->data.usb_info;
    const char * value                 = "未知";
    if(usb_managed(m) && !usb_enabled(m))
        value = row == USB_POWER ? "已关闭" : "未启用";
    else if(row == USB_POWER)
        value = usb_link_label(s);
    else if(s->mode == USB_OBSERVED) {
        if(row == USB_DEBUG)
            value = !s->adb ? "未配置"
                    : s->link == USB_CONFIGURED && s->adb_service == USB_YES && s->adb_endpoints == USB_YES
                        ? "ADB 已就绪"
                        : "已配置 ADB";
        if(row == USB_TRANSFER) value = s->mtp ? "已配置 MTP" : "未配置";
        if(row == USB_SHARE) value = usb_protocol_label(s);
    }
    return (settings_item_t){.kind = ITEM_INFO, .label = labels[row], .options = {value}};
}

static void enter(settings_model_t * m)
{
    m->usb               = (settings_usb_t){0};
    m->data.request_info = true;
}

static bool select_row(settings_model_t * m, int row)
{
    if(m->usb.detail) return usb_managed(m) && usb_manage_select(m, row);
    if(row < 0 || row >= TILE_COUNT) return false;
    m->tile = row;
    return true;
}

static bool input(settings_model_t * m, settings_key_t key)
{
    if(usb_managed(m) && m->usb.detail && usb_manage_input(m, key)) return true;
    if(key == NAV_SCAN || (m->usb.detail && key == NAV_ENTER)) {
        if(!m->data.usb_refresh) {
            /* Ignore an in-flight automatic sample predating this request. */
            m->data.usb_session++;
            m->data.request_info = m->data.usb_refresh = true;
            m->usb.refresh_ms                          = 1200;
        }
    } else if(key == NAV_BACK || (key == NAV_LEFT && m->usb.detail)) {
        if(!m->usb.detail) return false;
        m->usb.detail              = false;
        m->usb.toggle_focus        = false;
        m->usb.error               = NULL;
        m->data.usb_control.notice = NULL;
    } else if(key == NAV_UP || key == NAV_DOWN) {
        m->usb.toggle_focus        = false;
        m->data.usb_control.notice = NULL;
        m->tile                    = settings_cycle(m->tile, TILE_COUNT, key == NAV_UP ? -1 : 1);
    } else if(key == NAV_ENTER || key == NAV_RIGHT) {
        m->usb.detail = true;
    }
    return true;
}

static bool tick(settings_model_t * m, uint32_t elapsed)
{
    if(m->data.usb_control.reset_draft) {
        m->data.usb_control.reset_draft = false;
        if(usb_configuring(&m->usb)) {
            m->usb.draft = m->data.usb_network;
            m->usb.focus = USB_ADDRESS;
        }
        m->usb.keep = false;
    }
    if(!m->data.usb_refresh && m->usb.refresh_ms) {
        m->usb.refresh_ms = elapsed < m->usb.refresh_ms ? m->usb.refresh_ms - elapsed : 0;
        if(!m->usb.refresh_ms) return true;
    }
    return m->data.info_changed;
}

const settings_controller_t usb_info_controller = {
    .enter = enter, .select = select_row, .input = input, .item = item, .tick = tick};
