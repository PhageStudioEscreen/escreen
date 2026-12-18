#include "settings_model.h"

bool usb_test_enabled(const settings_model_t * m)
{
    /* A probe only describes the applied configuration, never a draft. */
    return usb_configuring(&m->usb) && m->backend->ping_usb && usb_network_enabled(m) && !usb_config_dirty(m);
}

void usb_test_reset(settings_model_t * m)
{
    m->usb.timed_out = false;
    if(m->backend->ping_usb && m->data.usb_ping.state != NET_PING_IDLE) m->backend->ping_usb(&m->data, NULL);
}

static void begin_step(settings_model_t * m)
{
    static const uint32_t duration[] = {[USB_STOP]      = 800,
                                        [USB_ENUMERATE] = 1300,
                                        [USB_CONNECT]   = 900,
                                        [USB_APPLY]     = 850,
                                        [USB_CHECK]     = NETWORK_CHECK_TIMEOUT_MS};
    usb_flow_t * f                   = &m->usb.flow;
    f->elapsed_ms                    = 0;
    f->duration_ms                   = f->step == f->count ? NETWORK_RESULT_MS : duration[f->steps[f->step]];
    if(f->step < f->count && f->steps[f->step] == USB_CHECK) {
        m->usb.timed_out = false;
        m->backend->ping_usb(&m->data, &m->data.usb_network);
    }
}

void usb_progress_start(settings_model_t * m, bool test_only)
{
    settings_usb_t * u = &m->usb;
    usb_flow_t * f     = &u->flow;
    bool enabled       = usb_network_enabled(m);
    *f                 = (usb_flow_t){.test_only = test_only};
    u->error           = NULL;
    /* These stages preview a gadget restart; the UI never controls USB. */
    if(!test_only) {
        if(enabled && u->draft.mode != m->data.usb_network.mode) {
            f->steps[f->count++] = USB_STOP;
            f->steps[f->count++] = USB_ENUMERATE;
            f->steps[f->count++] = USB_CONNECT;
        }
        f->steps[f->count++] = USB_APPLY;
    }
    if(enabled && m->backend->ping_usb) f->steps[f->count++] = USB_CHECK;
    begin_step(m);
}

void usb_progress_back(settings_model_t * m)
{
    settings_usb_t * u = &m->usb;
    usb_flow_t * f     = &u->flow;
    if(f->step < f->count && f->steps[f->step] == USB_CHECK) {
        usb_test_reset(m);
        if(!f->test_only) {
            /* The save already succeeded. Esc skips only the check. */
            f->step = f->count;
            begin_step(m);
            return;
        }
    }
    if(!f->test_only && f->step == f->count) u->focus = USB_CONFIG;
    *f = (usb_flow_t){0};
}

bool usb_progress_tick(settings_model_t * m, uint32_t elapsed_ms)
{
    settings_usb_t * u = &m->usb;
    usb_flow_t * f     = &u->flow;
    if(!f->count) return false;
    uint32_t remaining = f->duration_ms - f->elapsed_ms;
    f->elapsed_ms += elapsed_ms < remaining ? elapsed_ms : remaining;
    if(f->step == f->count) {
        if(f->elapsed_ms < NETWORK_RESULT_MS) return false;
        usb_progress_back(m);
        return true;
    }

    usb_step_t step = f->steps[f->step];
    if(step == USB_CHECK) {
        /* poll() publishes the result asynchronously. A missing reply or
         * stalled provider must not turn an applied configuration into a failure. */
        if(f->elapsed_ms < NETWORK_CHECK_MIN_MS) return false;
        if(m->data.usb_ping.state == NET_PING_RUNNING) {
            if(f->elapsed_ms < NETWORK_CHECK_TIMEOUT_MS) return false;
            usb_test_reset(m);
            u->timed_out = true;
        }
    } else {
        if(f->elapsed_ms < f->duration_ms) return false;
        if(step == USB_APPLY) {
            if(!m->backend->save_usb_network(&m->data, &u->draft)) {
                *f       = (usb_flow_t){0};
                u->error = "设置未保存，请重试";
                return true;
            }
            usb_test_reset(m);
        }
    }
    f->step++;
    begin_step(m);
    return true;
}
