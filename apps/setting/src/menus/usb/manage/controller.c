#include "settings_model.h"
#include <arpa/inet.h>

bool usb_managed(const settings_model_t * m)
{
    return m->backend->usb_command && m->data.usb_control.available && m->data.usb_info.mode == USB_OBSERVED;
}

static bool overlaps_wlan(const settings_model_t * m, const usb_network_t * network)
{
    const wifi_snapshot_t * w = &m->wifi.state;
    int id                    = w->connected;
    if(!w->enabled || !w->networks || id < 0 || id >= w->network_count || id >= WIFI_CAPACITY) return false;
    const settings_network_t * ap = &w->networks[id];
    struct in_addr a, b, ma, mb;
    if(inet_pton(AF_INET, settings_wifi_ip(ap, &w->ip[id], IP_ADDRESS), &a) != 1 ||
       inet_pton(AF_INET, settings_wifi_ip(ap, &w->ip[id], IP_MASK), &ma) != 1 ||
       inet_pton(AF_INET, network->value[IP_ADDRESS], &b) != 1 || inet_pton(AF_INET, network->value[IP_MASK], &mb) != 1)
        return false;
    return !((a.s_addr ^ b.s_addr) & ma.s_addr & mb.s_addr);
}

bool usb_config_action(const settings_model_t * m, int id)
{
    if(!usb_managed(m)) return id == USB_SAVE || (id == USB_TEST && usb_test_enabled(m));
    if(m->data.usb_control.phase != USB_IDLE || !usb_network_enabled(m)) return false;
    if(id == USB_SAVE) return m->data.usb_info.link == USB_CONFIGURED && usb_config_dirty(m);
    return id == USB_TEST && !usb_config_dirty(m) && m->data.usb_info.link == USB_CONFIGURED &&
           m->data.usb_info.carrier == USB_YES;
}

const char * usb_toggle_label(const settings_model_t * m)
{
    if(m->tile == USB_POWER) return usb_enabled(m) ? "关闭 USB" : "开启 USB";
    if(!usb_enabled(m)) return NULL;
    if(m->tile == USB_DEBUG) return settings_number(m, KEY_USB_ADB) ? "关闭 USB 调试" : "开启 USB 调试";
    if(m->tile == USB_TRANSFER) return settings_number(m, KEY_USB_MTP) ? "关闭文件传输" : "开启文件传输";
    return usb_network_enabled(m) ? "关闭共享" : "开启共享";
}

static bool has_config(const settings_model_t * m)
{
    return m->tile == USB_SHARE && usb_network_enabled(m);
}

static void begin(settings_model_t * m)
{
    settings_usb_t * u = &m->usb;
    usb_profile_t p    = usb_confirmed(&m->data);
    if(usb_configuring(u))
        p.network = u->draft;
    else if(m->tile == USB_POWER)
        p.enabled = !p.enabled;
    else if(m->tile == USB_DEBUG)
        p.adb = !p.adb;
    else if(m->tile == USB_TRANSFER)
        p.mtp = !p.mtp;
    else
        p.share = !p.share;
    if(p.enabled && p.share && overlaps_wlan(m, &p.network)) {
        u->error = "与 WLAN 网段冲突，请更换地址";
        if(usb_configuring(u)) u->focus = USB_ADDRESS;
        return;
    }
    u->keep = false;
    m->backend->usb_command(&m->data, USB_BEGIN, &p);
}

void usb_manage_apply(settings_model_t * m)
{
    if(!usb_config_action(m, USB_SAVE)) return;
    if(m->usb.draft.mode != m->data.usb_network.mode)
        m->usb.prompt = USB_ASK_CANCEL;
    else
        begin(m);
}

void usb_manage_test(settings_model_t * m)
{
    if(!usb_config_action(m, USB_TEST)) return;
    m->usb.error = NULL;
    m->backend->usb_command(&m->data, USB_PROBE, NULL);
}

bool usb_manage_select(settings_model_t * m, int index)
{
    settings_usb_t * u = &m->usb;
    usb_phase_t phase  = m->data.usb_control.phase;
    if(phase == USB_TRYING) {
        if(index != USB_RESTORE && index != USB_ACCEPT) return false;
        u->keep = index == USB_ACCEPT;
        return true;
    }
    if(phase != USB_IDLE) return phase == USB_REPORT && index == USB_DISMISS;
    if(u->prompt) {
        if(index != USB_ASK_START && index != USB_ASK_CANCEL) return false;
        u->prompt = index;
        return true;
    }
    if(u->confirm) return ip_confirm_select(&u->confirm, index);
    if(usb_configuring(u)) {
        if(u->editing || index < USB_WINDOWS || index > USB_TEST || (index >= USB_SAVE && !usb_config_action(m, index)))
            return false;
        u->focus = index;
        return true;
    }
    if(!((index == USB_TOGGLE && usb_toggle_label(m)) || (index == USB_CONFIG && has_config(m)))) return false;
    u->toggle_focus = index == USB_TOGGLE;
    return true;
}

static void active_input(settings_model_t * m, settings_key_t key)
{
    settings_usb_t * u = &m->usb;
    usb_control_t * c  = &m->data.usb_control;
    if(c->phase == USB_TRYING && (key == NAV_LEFT || key == NAV_RIGHT || key == NAV_DOWN || key == NAV_UP)) {
        u->keep = key == NAV_RIGHT || key == NAV_DOWN;
        return;
    }
    if(key != NAV_BACK && !(key == NAV_ENTER && (c->phase == USB_TRYING || c->phase == USB_REPORT))) return;
    bool keep  = c->phase == USB_TRYING && key == NAV_ENTER && u->keep;
    bool trial = c->phase == USB_TRYING;
    m->backend->usb_command(&m->data, keep ? USB_KEEP : USB_CANCEL, NULL);
    u->keep = false;
    if(trial && usb_configuring(u) && (!keep || c->saved)) {
        c->reset_draft = false;
        u->draft       = m->data.usb_network;
        u->focus       = usb_config_action(m, USB_TEST) ? USB_TEST : USB_ADDRESS;
    }
    if(c->saved && !usb_configuring(u)) u->toggle_focus = false;
}

bool usb_manage_input(settings_model_t * m, settings_key_t key)
{
    settings_usb_t * u = &m->usb;
    usb_control_t * c  = &m->data.usb_control;
    if(c->phase != USB_IDLE) {
        active_input(m, key);
        return true;
    }
    if(u->prompt) {
        if(key == NAV_BACK || key == NAV_ENTER) {
            bool apply = key == NAV_ENTER && u->prompt == USB_ASK_START;
            u->prompt  = 0;
            if(apply) begin(m);
        } else if(key != NAV_SCAN)
            u->prompt = key == NAV_RIGHT || key == NAV_DOWN ? USB_ASK_START : USB_ASK_CANCEL;
        return true;
    }
    c->notice = NULL;
    if(usb_configuring(u)) {
        usb_config_input(m, key);
        return true;
    }
    u->error = NULL;
    if(has_config(m) && (key == NAV_LEFT || key == NAV_RIGHT)) {
        u->toggle_focus = key == NAV_LEFT;
        return true;
    }
    if(key != NAV_ENTER || !usb_toggle_label(m)) return false;
    if(has_config(m) && !u->toggle_focus) {
        u->draft = m->data.usb_network;
        u->focus = USB_ADDRESS;
    } else if(usb_enabled(m) && m->data.usb_info.link != USB_CONFIGURED)
        u->error = "请先用数据线连接电脑";
    else
        u->prompt = USB_ASK_CANCEL;
    return true;
}
