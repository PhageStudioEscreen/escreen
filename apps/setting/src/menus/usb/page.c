#include "settings_model.h"
#include "power/option.h"
#include "status/option.h"
#include "tethering/option.h"
#include "mtp/option.h"
#include "adb/option.h"

#include <stdio.h>

bool usb_enabled(const settings_model_t * m)
{
    return settings_number(m, KEY_USB_ENABLED);
}

bool usb_network_enabled(const settings_model_t * m)
{
    return usb_enabled(m) && settings_number(m, KEY_USB_TETHERING);
}

bool usb_can_configure(const settings_model_t * m)
{
    return usb_network_enabled(m) && m->backend->save_usb_network != NULL;
}

static const char * summary(const settings_model_t * m, char scratch[SETTINGS_SUMMARY_SIZE])
{
    if(usb_managed(m) && !usb_enabled(m)) return "已关闭";
    if(m->data.usb_info.mode != USB_DEMO) return usb_link_label(&m->data.usb_info);
    if(!usb_enabled(m)) return "已关闭";
    if(!usb_can_configure(m)) return usb_status(m);
    snprintf(scratch, SETTINGS_SUMMARY_SIZE, "%s · %s", usb_status(m), usb_platform(m->data.usb_network.mode));
    return scratch;
}

static void enter(settings_model_t * m)
{
    m->usb.return_focus = USB_DEBUG;
    m->usb.focus        = usb_enabled(m) ? USB_DEBUG : USB_POWER;
}

static bool select_item(settings_model_t * m, int index)
{
    settings_usb_t * u = &m->usb;
    if(u->editing || u->flow.count) return false;
    if(u->confirm) return ip_confirm_select(&u->confirm, index);
    if(index < 0 || index > USB_TEST || (index >= USB_WINDOWS) != usb_configuring(u)) return false;
    if(!usb_enabled(m) && index != USB_POWER) return false;
    if(index >= USB_CONFIG && !usb_can_configure(m)) return false;
    if(index == USB_TEST && !usb_test_enabled(m)) return false;
    if(index == USB_POWER && u->focus != USB_POWER) u->return_focus = u->focus;
    u->focus = index;
    return true;
}

static bool input(settings_model_t * m, settings_key_t key)
{
    settings_usb_t * u = &m->usb;
    if(u->flow.count) {
        if(key == NAV_BACK) usb_progress_back(m);
        return true;
    }
    if(usb_configuring(u)) {
        usb_config_input(m, key);
        return true;
    }
    if(key == NAV_BACK) return false;
    if(key == NAV_LEFT) {
        select_item(m, USB_POWER);
    } else if(!usb_enabled(m) && (u->focus != USB_POWER || key != NAV_ENTER)) {
        return true;
    } else if(u->focus == USB_POWER && key == NAV_RIGHT) {
        if(!select_item(m, u->return_focus)) u->focus = USB_SHARE;
    } else if(key == NAV_UP || key == NAV_DOWN) {
        int last = usb_can_configure(m) ? USB_CONFIG : USB_SHARE;
        if(key == NAV_UP)
            u->focus = u->focus <= USB_DEBUG ? last : u->focus - 1;
        else
            u->focus = u->focus >= last ? USB_DEBUG : u->focus + 1;
    } else if(u->focus == USB_CONFIG && (key == NAV_ENTER || key == NAV_RIGHT)) {
        if(!usb_can_configure(m)) {
            u->focus = USB_SHARE;
            return true;
        }
        u->draft = m->data.usb_network;
        u->focus = u->draft.mode == USB_ECM ? USB_MAC_LINUX : USB_WINDOWS;
    } else if(key == NAV_ENTER) {
        setting_id_t id = settings_item(m, u->focus).key;
        m->write_failed = !settings_change(m, id, !settings_number(m, id));
        /* A single master write must never overwrite the individual preferences. */
        if(!m->write_failed && (id == KEY_USB_ENABLED || id == KEY_USB_TETHERING)) usb_test_reset(m);
    }
    return true;
}

static const settings_controller_t controller = {
    .enter = enter, .select = select_item, .input = input, .tick = usb_progress_tick};

const settings_page_def_t usb_page = {
    .title      = "USB",
    .icon       = "usb",
    .summary    = summary,
    .items      = {[USB_POWER]    = &usb_power_option,
                   [USB_DEBUG]    = &adb_option,
                   [USB_TRANSFER] = &mtp_option,
                   [USB_SHARE]    = &tethering_option},
    .controller = &controller,
};
