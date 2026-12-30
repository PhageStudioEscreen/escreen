#include "menus/usb/view.h"

void usb_network_status_show(void)
{
    const settings_model_t * m = &setting_ui.model;
    const settings_usb_t * u   = &m->usb;
    if(usb_managed(m)) {
        const usb_control_t * c = &m->data.usb_control;
        if(u->error)
            ui_network_status(u->error, 0xff928f);
        else if(c->notice)
            ui_network_status(c->notice, c->failed ? CONNECTED : 0x7addb6);
        else if(m->data.usb_info.link != USB_CONFIGURED)
            ui_network_status("未连接电脑，仅可编辑", CONNECTED);
        else if(u->draft.mode != m->data.usb_network.mode)
            ui_network_status("切换模式将短暂断开 USB", CONNECTED);
        else if(usb_config_dirty(m))
            ui_network_status("未保存 · 可试用 30 秒", CONNECTED);
        else
            ui_network_status("电脑共享网络给屏幕", MUTED);
        return;
    }
    if(u->flow.step < u->flow.count) {
        if(u->flow.steps[u->flow.step] == USB_CHECK)
            ui_network_result(NET_PING_RUNNING);
        else
            ui_network_status("正在配置", MUTED);
        return;
    }
    if(usb_configuring(u) && !u->flow.count) {
        if(u->error && !u->editing) {
            ui_network_status(u->error, 0xff928f);
            return;
        }
        if(usb_config_dirty(m)) {
            const char * hint = u->draft.mode != m->data.usb_network.mode ? "未保存 · 保存后 USB 将短暂断开"
                                : m->backend->ping_usb                    ? "未保存 · 保存后自动测试"
                                                                          : "有未保存的更改";
            ui_network_status(hint, CONNECTED);
            return;
        }
    }
    if(!m->backend->ping_usb)
        ui_network_status("暂不支持网络测试", MUTED);
    else if(u->timed_out || m->data.usb_ping.state != NET_PING_IDLE)
        ui_network_result(u->timed_out ? NET_PING_NO_REPLY : m->data.usb_ping.state);
    else
        ui_network_status("尚未测试", MUTED);
}

bool usb_progress_update(void)
{
    static const char * const messages[] = {
        [USB_STOP] = "正在停止 USB",      [USB_ENUMERATE] = "等待电脑重新识别 USB", [USB_CONNECT] = "正在重新连接电脑",
        [USB_APPLY] = "正在配置 IP 地址", [USB_CHECK] = "正在测试互联网连接",
    };
    const settings_model_t * m = &setting_ui.model;
    const usb_flow_t * f       = &m->usb.flow;
    if(!f->count) return false;
    bool done     = f->step == f->count;
    bool checking = !done && f->steps[f->step] == USB_CHECK;
    const char * message;
    const char * note = NULL;
    if(done) {
        message = f->test_only ? "测试完成" : "配置完成";
        if(m->usb.timed_out || m->data.usb_ping.state == NET_PING_NO_REPLY)
            note = "请检查网络设置后重试";
        else if(m->data.usb_ping.state == NET_PING_UNAVAILABLE)
            note = "暂时无法测试，请稍后重试";
        else if(!f->test_only)
            note = m->data.usb_network.value[IP_ADDRESS];
    } else {
        message = messages[f->steps[f->step]];
        if(checking)
            note = ui_network_check_note;
        else if(f->steps[f->step] == USB_APPLY)
            note = m->usb.draft.value[IP_ADDRESS];
    }
    usb_network_status_show();
    bool updated = ui_steps_update(f->step, f->elapsed_ms, f->duration_ms, message, note);
    if(checking && !f->test_only) lv_label_set_text(setting_ui.hint_back, "跳过");
    return updated;
}

void usb_progress_show(void)
{
    static const char * const steps[] = {
        [USB_STOP] = "停止 USB", [USB_ENUMERATE] = "重新枚举", [USB_CONNECT] = "连接",
        [USB_APPLY] = "配置 IP", [USB_CHECK] = "测试网络",
    };
    const settings_usb_t * u = &setting_ui.model.usb;
    const usb_flow_t * f     = &u->flow;
    ui_footer(false, true);
    ui_radio_heading(f->test_only ? "USB  /  网络测试" : "USB  /  网络配置", "", usb_platform(u->draft.mode), MUTED);
    const char * labels[USB_STEP_COUNT];
    for(unsigned i = 0; i < f->count; i++) labels[i] = steps[f->steps[i]];
    ui_steps_create(labels, f->count);
    usb_progress_update();
}
