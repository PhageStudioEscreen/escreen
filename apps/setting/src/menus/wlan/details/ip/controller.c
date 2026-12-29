#include "menus/wlan/controller.h"
#include "core/ipv4.h"

#include "address/option.h"
#include "router/option.h"
#include "mask/option.h"
#include "dns/option.h"

#include <stdio.h>

const wifi_ip_field_t * const wifi_ip_fields[IP_FIELDS] = {
    [IP_ADDRESS] = &address_field,
    [IP_ROUTER]  = &router_field,
    [IP_MASK]    = &mask_field,
    [IP_DNS]     = &dns_field,
};

const char * settings_wifi_ip(const settings_network_t * net, const wifi_ip_config_t * config, int field)
{
    const char * value = config->manual ? config->value[field] : wifi_ip_fields[field]->dhcp(net);
    return value ? value : "";
}

bool settings_wifi_submit_ip(settings_wifi_t * w, const char * text)
{
    wifi_ip_editor_t * e = &w->editor;
    if(!e->editing) return false;
    e->error = ipv4_set_field(e->draft.value, e->focus, text);
    if(e->error) return false;
    e->editing = false;
    return true;
}

bool wifi_ip_dirty(const settings_wifi_t * w)
{
    return w->editor.open && !wifi_ip_equal(&w->editor.draft, &w->state.ip[w->state.connected]);
}

void wifi_ip_input(settings_wifi_t * w, settings_key_t key)
{
    wifi_ip_editor_t * e = &w->editor;
    if(e->confirm) {
        if(ip_confirm_discard(&e->confirm, key)) *e = (wifi_ip_editor_t){0};
        return;
    }
    if(key == NAV_SCAN) return;
    if(key == NAV_BACK) {
        if(e->editing) {
            e->editing = false;
            e->error   = NULL;
        } else if(wifi_ip_dirty(w))
            e->confirm = IP_KEEP_EDITING;
        else
            *e = (wifi_ip_editor_t){0};
        return;
    }
    if(e->editing) return;
    e->error = NULL;
    if(key == NAV_ENTER) {
        if(e->focus == IP_SAVE) {
            if(e->draft.manual) {
                e->error = ipv4_validate_static(e->draft.value, &e->focus);
                if(e->error) return;
            }
            w->backend->save_ip(&w->state, w->state.connected, &e->draft);
            /* Keep a correctable draft until the manager publishes success. */
            if(!w->state.flow.count && !w->state.failure) *e = (wifi_ip_editor_t){0};
        } else if(e->focus == IP_MODE) {
            e->draft.manual = !e->draft.manual;
        } else {
            e->editing = true;
        }
    } else if(key == NAV_LEFT || key == NAV_RIGHT) {
        if(e->focus == IP_MODE)
            e->draft.manual = key == NAV_RIGHT;
        else if(e->focus < IP_FIELDS)
            e->focus ^= 1;
    } else {
        bool down = key == NAV_DOWN;
        if(e->focus == IP_MODE)
            e->focus = down && e->draft.manual ? IP_ADDRESS : IP_SAVE;
        else if(e->focus == IP_SAVE)
            e->focus = !down && e->draft.manual ? IP_MASK : IP_MODE;
        else if(e->focus < IP_MASK)
            e->focus = down ? e->focus + 2 : IP_MODE;
        else
            e->focus = down ? IP_SAVE : e->focus - 2;
    }
}

void wifi_ip_open(settings_wifi_t * w, int id)
{
    w->editor                = (wifi_ip_editor_t){.open = true, .focus = IP_MODE, .draft = w->state.ip[id]};
    wifi_ip_config_t * draft = &w->editor.draft;
    if(!draft->value[IP_ADDRESS][0]) {
        for(int i = 0; i < IP_FIELDS; i++) {
            const char * value = settings_wifi_ip(&w->state.networks[id], &w->state.ip[id], i);
            snprintf(draft->value[i], sizeof(draft->value[i]), "%s", value);
        }
    }
}
