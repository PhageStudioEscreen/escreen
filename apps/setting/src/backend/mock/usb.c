#include "backend/mock/usb.h"
#include "backend/mock/network_ping.h"
#include "core/ipv4.h"

#include <arpa/inet.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static bool scenario(const char * key, const char * option)
{
    const char * value = getenv(key);
    return value && !strcmp(value, option);
}

/* A USB-only fixture. No host interface, command or resolver is accessed. */
static usb_result_t diagnosis(const usb_info_t * info)
{
    if(info && (info->link != USB_CONFIGURED || info->carrier != USB_YES)) return USB_NO_LINK;
    if(scenario("PGS_SIM_USB_TEST", "gateway") || (info && info->route != USB_YES)) return USB_NO_GATEWAY;
    if(scenario("PGS_SIM_USB_TEST", "dns")) return USB_NO_DNS;
    if(scenario("PGS_SIM_USB_TEST", "offline")) return USB_NO_INTERNET;
    if(scenario("PGS_SIM_USB_TEST", "timeout")) return USB_TIMEOUT;
    return USB_REACHABLE;
}

/* The original editor is still usable for layout regression. */
void mock_ping_usb(settings_data_t * data, const usb_network_t * config)
{
    data->usb_ping.state = config ? NET_PING_RUNNING : NET_PING_IDLE;
}

bool mock_poll_usb_ping(settings_data_t * data, uint32_t elapsed)
{
    (void)elapsed;
    if(data->usb_ping.state != NET_PING_RUNNING) return false;
    usb_result_t result = diagnosis(NULL);
    if(result == USB_TIMEOUT) return false;
    data->usb_ping.state = result == USB_REACHABLE ? NET_PING_ONLINE : NET_PING_NO_REPLY;
    return true;
}

static void project(settings_data_t * data, const usb_profile_t * profile, bool attached)
{
    bool active       = profile->enabled && attached;
    bool debug        = profile->enabled && profile->adb;
    bool transfer     = profile->enabled && profile->mtp;
    usb_info_t * info = &data->usb_info;
    *info             = (usb_info_t){.mode          = USB_OBSERVED,
                                     .controller    = "ff740000.usb",
                                     .link          = active ? USB_CONFIGURED : USB_DETACHED,
                                     .adb           = debug,
                                     .mtp           = transfer,
                                     .adb_service   = debug ? USB_YES : USB_NO,
                                     .adb_endpoints = debug ? USB_YES : USB_NO,
                                     .mtp_service   = transfer ? USB_YES : USB_NO};
    if(active) strcpy(info->speed, "high-speed");
    if(!profile->enabled || !profile->share) return;
    const usb_network_t * net = &profile->network;
    info->network             = net->mode == USB_ECM ? USB_NET_ECM : USB_NET_RNDIS;
    strcpy(info->interface, "usb0");
    info->carrier = info->ipv4 = info->route = active ? USB_YES : USB_NO;
    if(!active) return;
    struct in_addr mask;
    if(inet_pton(AF_INET, net->value[IP_MASK], &mask) != 1) return;
    snprintf(info->address, sizeof(info->address), "%s/%d", net->value[IP_ADDRESS], __builtin_popcount(mask.s_addr));
    strcpy(info->gateway, net->value[IP_ROUTER]);
}

static void set_confirmed(settings_data_t * data, const usb_profile_t * p)
{
    data->values[KEY_USB_ENABLED].number   = p->enabled;
    data->values[KEY_USB_ADB].number       = p->adb;
    data->values[KEY_USB_MTP].number       = p->mtp;
    data->values[KEY_USB_TETHERING].number = p->share;
    data->usb_network                      = p->network;
}

void mock_usb_init(settings_data_t * data, const char * mode)
{
    if(mode && !strcmp(mode, "editor")) return;
    if(mode && !strcmp(mode, "missing")) {
        data->usb_info = (usb_info_t){.mode = USB_NO_UDC};
        return;
    }
    data->usb_control        = (usb_control_t){.available = true};
    usb_profile_t profile    = usb_confirmed(data);
    data->usb_control.notice = mock_usb_load(&profile, &data->usb_control.revision);
    data->usb_control.failed = data->usb_control.notice != NULL;
    set_confirmed(data, &profile);
    project(data, &profile, !mode || strcmp(mode, "offline"));
}

static void finish(settings_data_t * data, const char * notice, bool failed)
{
    usb_control_t * c = &data->usb_control;
    c->phase          = USB_IDLE;
    c->remaining_ms   = 0;
    c->notice         = notice;
    c->failed         = failed;
}

static void restore(settings_data_t * data, const char * reason, bool detached)
{
    usb_profile_t old = usb_confirmed(data);
    project(data, &old, !detached);
    data->usb_control.reset_draft = true;
    finish(data, reason, true);
}

static void probe(settings_data_t * data)
{
    usb_control_t * c = &data->usb_control;
    c->phase          = USB_TESTING;
    c->result         = diagnosis(&data->usb_info);
    c->remaining_ms   = c->result == USB_TIMEOUT ? NETWORK_CHECK_TIMEOUT_MS : 1800;
}

static bool lost_link(const settings_data_t * data)
{
    const usb_control_t * c = &data->usb_control;
    bool expected           = c->phase == USB_TRYING ? c->candidate.enabled : data->values[KEY_USB_ENABLED].number;
    return expected && data->usb_info.link != USB_CONFIGURED;
}

void mock_usb_command(settings_data_t * data, usb_command_t command, const usb_profile_t * candidate)
{
    usb_control_t * c = &data->usb_control;
    if(!c->available) return;
    if(command == USB_CANCEL) {
        if(c->phase == USB_TRYING || c->phase == USB_APPLYING) {
            bool applied = c->phase == USB_TRYING;
            restore(data, applied ? "已恢复原配置" : "已取消试用", lost_link(data));
            c->reset_draft = applied;
        } else if(c->phase == USB_TESTING || c->phase == USB_REPORT)
            finish(data, c->saved ? "配置已保存" : NULL, false);
        return;
    }
    if(command == USB_KEEP) {
        if(c->phase != USB_TRYING || !c->remaining_ms) return;
        if(lost_link(data) || data->audio_suspended) {
            restore(data, "试用中断，已恢复", lost_link(data));
            return;
        }
        const char * error = scenario("PGS_SIM_USB_FAULT", "save") ? "保存失败，已恢复原配置"
                                                                   : mock_usb_save(&c->candidate, &c->revision);
        if(error) {
            restore(data, error, false);
            c->reset_draft = false; /* Keep valid input for a retry. */
            return;
        }
        const usb_profile_t * p = &c->candidate;
        bool test               = p->enabled && p->share &&
                    (!data->values[KEY_USB_TETHERING].number || p->network.mode != data->usb_network.mode ||
                     !ipv4_values_equal(p->network.value, data->usb_network.value));
        set_confirmed(data, p);
        c->saved       = true;
        data->feedback = FEEDBACK_SAVED;
        finish(data, "配置已保存", false);
        if(test) probe(data);
        return;
    }
    if(c->phase != USB_IDLE) return;
    c->reset_draft = false;
    c->saved       = false;
    c->notice      = NULL;
    c->failed      = false;
    if(command == USB_PROBE) {
        probe(data);
        return;
    }
    if(command != USB_BEGIN || !candidate) return;
    usb_profile_t old = usb_confirmed(data);
    if(candidate->enabled && !candidate->adb && !candidate->mtp && !candidate->share) {
        finish(data, "至少保留一项 USB 功能", true);
        return;
    }
    /* A restored master-off profile masks the physical cable state. */
    if(lost_link(data) || data->audio_suspended || scenario("PGS_SIM_USB", "offline")) {
        finish(data, "请先用数据线连接电脑", true);
        return;
    }
    int invalid;
    if(candidate->share && ipv4_validate_static(candidate->network.value, &invalid)) {
        finish(data, "请检查网络配置", true);
        return;
    }
    c->rebind = old.enabled != candidate->enabled || old.adb != candidate->adb || old.mtp != candidate->mtp ||
                old.share != candidate->share || old.network.mode != candidate->network.mode;
    if(c->rebind && old.mtp && scenario("PGS_SIM_USB_FAULT", "busy")) {
        finish(data, "文件传输中，请稍后重试", true);
        return;
    }
    c->candidate    = *candidate;
    c->phase        = USB_APPLYING;
    c->remaining_ms = c->rebind ? 1600 : 650;
}

bool mock_usb_tick(settings_data_t * data, uint32_t elapsed)
{
    usb_control_t * c = &data->usb_control;
    if(c->phase == USB_IDLE) return false;
    if(data->audio_suspended || !data->usb_watched) {
        mock_usb_command(data, USB_CANCEL, NULL);
        return true;
    }
    if(c->phase == USB_REPORT) {
        if(c->result == USB_NO_LINK || (!lost_link(data) && data->usb_info.carrier == USB_YES)) return false;
        c->result = USB_NO_LINK;
        return true;
    }
    uint32_t before = c->remaining_ms;
    c->remaining_ms = elapsed < before ? before - elapsed : 0;
    if(c->phase == USB_TESTING) {
        if(lost_link(data) || data->usb_info.carrier != USB_YES) c->result = USB_NO_LINK;
        if(c->remaining_ms && c->result != USB_NO_LINK) return false;
        c->phase = USB_REPORT;
        return true;
    }
    if(lost_link(data) || (c->phase == USB_TRYING && c->candidate.enabled && scenario("PGS_SIM_USB_FAULT", "drop") &&
                           c->remaining_ms <= USB_TRIAL_MS - 2000)) {
        restore(data, "连接中断，已恢复", true);
        return true;
    }
    if(c->phase == USB_APPLYING) {
        if(c->remaining_ms) return false;
        if(scenario("PGS_SIM_USB_FAULT", "apply")) {
            restore(data, "应用失败，已恢复原配置", false);
            c->reset_draft = false;
        } else if(elapsed - before >= USB_TRIAL_MS)
            restore(data, "试用超时，已恢复", false);
        else {
            project(data, &c->candidate, true);
            c->phase        = USB_TRYING;
            c->remaining_ms = USB_TRIAL_MS - (elapsed - before);
        }
        return true;
    }
    if(!c->remaining_ms) restore(data, "试用超时，已恢复", false);
    return (before + 999) / 1000 != (c->remaining_ms + 999) / 1000;
}
