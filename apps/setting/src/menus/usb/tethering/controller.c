#include "settings_model.h"
#include "core/ipv4.h"

const char * usb_protocol(usb_mode_t mode)
{
    return mode == USB_ECM ? "ECM" : "RNDIS";
}

const char * usb_platform(usb_mode_t mode)
{
    return mode == USB_ECM ? "macOS / Linux" : "Windows";
}

bool usb_submit_ip(settings_usb_t * u, const char * text)
{
    if(!u->editing || u->focus < USB_ADDRESS || u->focus >= USB_SAVE) return false;
    if(u->invalid_input) {
        u->error = "输入无效，请删除或清空后重试";
        return false;
    }
    u->error = ipv4_set_field(u->draft.value, u->focus - USB_ADDRESS, text);
    if(u->error) return false;
    u->editing = false;
    return true;
}

bool usb_config_dirty(const settings_model_t * m)
{
    if(!usb_configuring(&m->usb)) return false;
    const usb_network_t * draft = &m->usb.draft;
    const usb_network_t * saved = &m->data.usb_network;
    return draft->mode != saved->mode || !ipv4_values_equal(draft->value, saved->value);
}

void usb_config_input(settings_model_t * m, settings_key_t key)
{
    settings_usb_t * u = &m->usb;
    if(u->confirm) {
        if(ip_confirm_discard(&u->confirm, key)) {
            u->focus = USB_CONFIG;
            u->error = NULL;
        }
        return;
    }
    if(key == NAV_BACK) {
        if(u->editing) {
            u->editing       = false;
            u->invalid_input = false;
            u->error         = NULL;
        } else if(usb_config_dirty(m))
            u->confirm = IP_KEEP_EDITING;
        else {
            u->focus = USB_CONFIG;
            u->error = NULL;
        }
        return;
    }
    if(u->editing) return;
    if(key == NAV_SCAN || (key == NAV_ENTER && u->focus == USB_TEST)) {
        if(usb_managed(m))
            usb_manage_test(m);
        else if(usb_test_enabled(m))
            usb_progress_start(m, true);
        return;
    }

    u->error = NULL;
    if(key == NAV_ENTER) {
        if(u->focus == USB_SAVE) {
            int field;
            u->error = ipv4_validate_static(u->draft.value, &field);
            if(u->error)
                u->focus = USB_ADDRESS + field;
            else if(usb_managed(m))
                usb_manage_apply(m);
            else
                usb_progress_start(m, false);
        } else if(u->focus < USB_ADDRESS)
            u->draft.mode = u->focus == USB_WINDOWS ? USB_RNDIS : USB_ECM;
        else
            u->editing = true;
        return;
    }

    /* Move in columns, including wraparound. Never focus a disabled Test. */
    int position = u->focus - USB_WINDOWS;
    if(key == NAV_LEFT || key == NAV_RIGHT)
        position ^= 1;
    else
        position = settings_cycle(position, USB_TEST - USB_WINDOWS + 1, key == NAV_UP ? -2 : 2);
    u->focus = USB_WINDOWS + position;
    if(usb_managed(m) && u->focus >= USB_SAVE) {
        if(usb_config_action(m, u->focus)) return;
        int other = u->focus == USB_SAVE ? USB_TEST : USB_SAVE;
        if(usb_config_action(m, other))
            u->focus = other;
        else
            u->focus = key == NAV_UP ? USB_MASK : USB_WINDOWS;
    } else if(u->focus == USB_TEST && !usb_test_enabled(m))
        u->focus = USB_SAVE;
}
